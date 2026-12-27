"""Runs scripted test runs of the game in Dolphin, without the Wii.

Each script (scene/autotest.h: run, wait, view, stick, press, expect) goes
onto Dolphin's emulated SD card as guar/autotest.txt with a pack, the game
runs headless with no video, and its log (sent to Dolphin's output) is
read: every "expect" line logs ok or FAILED, and the run ends at "done". A
script's "pad" lines press the buttons of Dolphin's controllers (PADS).
A read or write Dolphin reports as invalid (the Wii would crash) fails it.
With --shots, Dolphin draws the game (Vulkan), and each "shot" line's
picture becomes a PNG named after its label. A script with the line
"# no pack" runs without game data.

Usage:
  python3 tools/autotest.py --dolphin PATH --pack guar.pak SCRIPT [SCRIPT...]

  --dolphin  a Dolphin built with ENABLE_NOGUI and ENABLE_HEADLESS
             (dolphin-emu-nogui), or $DOLPHIN_NOGUI
  --pack     the pack to test with (tests/game/make_world.py makes a
             made-up game for the scripts in tests/game/)
  --dol      the game (default: guar.dol)
  --user     Dolphin's user folder to use (default: a fresh one in /tmp)
  --timeout  seconds a script may take (default 120)
  --shots    a folder for the scripts' screenshots (a folder each), drawn
             with --video (default Vulkan; without --shots, Null: nothing
             is drawn)

Exits 0 when every script ran to the end with nothing failed.
"""

import argparse
import os
import queue
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "converter"))
import shots  # noqa: E402  (tools/converter/shots.py)

# As fast as it goes, not at a Wii's speed: the game sees the same time pass.
DOLPHIN_INI = """[Core]
GFXBackend = {video}
EmulationSpeed = 0.0
WiiSDCard = True
WiiSDCardEnableFolderSync = True
CPUThread = True
[Interface]
ConfirmStop = False
UsePanicHandlers = False
[Analytics]
PermissionAsked = True
Enabled = False
"""

# The game reads the picture back from memory (gfx/screenshot.c), so Dolphin
# has to put it there rather than keep it on the PC's graphics card.
GFX_INI = """[Hacks]
XFBToTextureEnable = False
"""

LOGGER_INI = """[Logs]
OSREPORT = True
OSREPORT_HLE = True
MASTER = True
[Options]
Verbosity = 4
WriteToConsole = True
WriteToFile = False
"""

# The controllers a script's "pad" lines work, each through a named pipe
# (Dolphin's Pipes input): where its settings are, its buttons, and its
# sticks, each as one of the pipe's. "plug" is what's in the Wii Remote.
PADS = {
    "gamecube": (
        "",
        {"A": "A", "B": "B", "X": "X", "Y": "Y", "Z": "Z", "Start": "START"},
        {"Main Stick": "MAIN", "C-Stick": "C"},
    ),
    "wiimote": (
        "",
        {"A": "A", "B": "B", "1": "X", "2": "Y", "+": "START", "Home": "Z", "-": "L"},
        {"IR": "MAIN"},  # where it points
    ),
    "nunchuk": ("Nunchuk/", {"C": "A", "Z": "B"}, {"Stick": "MAIN"}),
    "classic": (
        "Classic/",
        {"A": "A", "B": "B", "X": "X", "Y": "Y", "ZL": "L", "ZR": "R", "+": "START", "-": "Z"},
        {"Left Stick": "MAIN", "Right Stick": "C"},
    ),
    "plug": ("", {"nunchuk": "A", "classic": "B"}, {}),
}
NO_PACK = "# no pack"  # a script's line: it runs without game data
D_PAD = {"Up": "D_UP", "Down": "D_DOWN", "Left": "D_LEFT", "Right": "D_RIGHT"}
PAD_LINE = re.compile(r"autotest: pad (\w+) (press|release|stick|point) (.+?) \(line \d+\)")


def pad_settings(*names: str) -> str:
    """Dolphin's settings for these controllers: which input is which."""
    lines = []
    for name in names:
        prefix, buttons, sticks = PADS[name]
        for button, pipe in buttons.items():
            lines.append(f"{prefix}Buttons/{button} = `Pipe/0/{name}:Button {pipe}`")
        if name != "nunchuk":
            for way, pipe in D_PAD.items():
                lines.append(f"{prefix}D-Pad/{way} = `Pipe/0/{name}:Button {pipe}`")
        for stick, pipe in sticks.items():
            for way, axis in {"Up": "Y +", "Down": "Y -", "Left": "X -", "Right": "X +"}.items():
                lines.append(f"{prefix}{stick}/{way} = `Pipe/0/{name}:Axis {pipe} {axis}`")
    return "\n".join(lines) + "\n"


class Pads:
    """Dolphin's controllers, worked as a script's "pad" lines say."""

    def __init__(self, user: Path):
        self.folder = user / "Pipes"
        self.pipes: dict[str, int] = {}

    def follow(self, text: str) -> None:
        """Does what a line of the game's log asks for, if it's a "pad"."""
        asked = PAD_LINE.search(text)
        if not asked:
            return
        name, what, rest = asked.groups()
        if name not in PADS:
            raise SystemExit(f"no controller {name!r} in PADS: {text}")
        _prefix, buttons, sticks = PADS[name]
        if what in ("stick", "point"):
            x, y = (float(v) / 2.0 + 0.5 for v in rest.split())
            command = f"SET {next(iter(sticks.values()))} {x} {y}"
        else:
            named = {**buttons, **D_PAD, **({"L": "L", "R": "R"} if name == "gamecube" else {})}
            if rest not in named:
                raise SystemExit(f"no button {rest!r} on the {name}: {text}")
            command = f"{what.upper()} {named[rest]}"
        if name not in self.pipes:
            self.pipes[name] = os.open(self.folder / name, os.O_WRONLY | os.O_NONBLOCK)
        os.write(self.pipes[name], (command + "\n").encode())

    def close(self) -> None:
        for pipe in self.pipes.values():
            os.close(pipe)


def prepare(user: Path, pack: Path, script: Path, video: str) -> Path:
    """Dolphin's settings and its SD card; returns the card's guar folder."""
    (user / "Config").mkdir(parents=True, exist_ok=True)
    (user / "Config" / "Dolphin.ini").write_text(DOLPHIN_INI.format(video=video))
    (user / "Config" / "GFX.ini").write_text(GFX_INI)
    (user / "Config" / "Logger.ini").write_text(LOGGER_INI)
    (user / "Config" / "GCPadNew.ini").write_text(
        "[GCPad1]\nDevice = Pipe/0/gamecube\n"  # plugged in only with a device
        + pad_settings("gamecube")
        + "Triggers/L = `Pipe/0/gamecube:Button L`\nTriggers/R = `Pipe/0/gamecube:Button R`\n"
    )
    (user / "Config" / "WiimoteNew.ini").write_text(
        "[Wiimote1]\nSource = 1\nDevice = Pipe/0/wiimote\n"
        + pad_settings("wiimote", "nunchuk", "classic")
        + "Extension = `Pipe/0/plug:Button A` + 2 * `Pipe/0/plug:Button B`\n"
    )
    (user / "Pipes").mkdir(exist_ok=True)
    for name in PADS:
        if not (user / "Pipes" / name).exists():
            os.mkfifo(user / "Pipes" / name)
    sd = user / "Load" / "WiiSDSync" / "guar"
    if sd.exists():
        shutil.rmtree(sd)
    (sd / "data").mkdir(parents=True)
    if NO_PACK not in script.read_text().splitlines():
        shutil.copyfile(pack, sd / "data" / "guar.pak")
    shutil.copyfile(script, sd / "autotest.txt")
    save = pack.with_name(f"{script.stem}.gws")  # a saved world for "ws load"
    if save.exists():
        (sd / "saves").mkdir()
        shutil.copyfile(save, sd / "saves" / "world.gws")
    return sd


def save_shots(guar: Path, out: Path) -> list[Path]:
    """The pictures the run saved (guar/screenshots) copied into out,
    numbered in order and named after their descriptions."""
    saved = []
    for number, shot in enumerate(shots.on_card(guar), 1):
        label = shots.description(shot.read_bytes())
        name = re.sub(r"[^a-z0-9]+", "-", label.lower()).strip("-") or "shot"
        target = out / f"{number:02d}-{name}.png"
        out.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(shot, target)
        saved.append(target)
    return saved


def run(dolphin: str, user: Path, dol: Path, timeout: float) -> tuple[list[str], bool]:
    """The game's autotest lines, warnings, and what "print" put in the log,
    and whether it got to "done"."""
    proc = subprocess.Popen(
        [dolphin, "-u", str(user), "-p", "headless", "-e", str(dol)],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        errors="replace",
    )
    out: queue.Queue = queue.Queue()

    def reader():
        for line in proc.stdout:
            out.put(line)
        out.put(None)

    threading.Thread(target=reader, daemon=True).start()
    pads = Pads(user)
    lines, done = [], False
    deadline = time.monotonic() + timeout
    try:
        while not done and time.monotonic() < deadline:
            try:
                line = out.get(timeout=0.5)
            except queue.Empty:
                continue
            if line is None:
                break
            if "Invalid read from" in line or "Invalid write to" in line:
                # Dolphin's warning (MASTER log) for an access the Wii would
                # crash on; with no MMU emulated, the game carries on.
                lines.append("FAILED: Dolphin: " + line.split("Warning: ", 1)[-1].strip())
                continue
            if "OSREPORT" not in line:
                continue
            text = line.split(": ", 1)[-1].strip()  # after Dolphin's prefix
            if "autotest:" in text or " warn " in text or " info  console:" in text:
                lines.append(text)
            pads.follow(text)
            done = "autotest: done:" in text
    finally:
        pads.close()
        # Stopped as a person would, so Dolphin writes its SD card back to
        # the folder (the screenshots); killed if it doesn't stop.
        proc.send_signal(signal.SIGTERM)
        try:
            proc.wait(timeout=60)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
    return lines, done


def main(argv=None) -> int:
    p = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    p.add_argument("scripts", nargs="+", type=Path)
    p.add_argument("--dolphin", default=os.environ.get("DOLPHIN_NOGUI"))
    p.add_argument("--pack", type=Path, required=True)
    p.add_argument("--dol", type=Path, default=Path("guar.dol"))
    p.add_argument("--user", type=Path)
    p.add_argument("--timeout", type=float, default=120.0)
    p.add_argument("--shots", type=Path)
    p.add_argument("--video", choices=["Null", "Vulkan", "OGL", "Software Renderer"])
    args = p.parse_args(argv)
    if not args.dolphin:
        print("no Dolphin: --dolphin PATH or DOLPHIN_NOGUI (a dolphin-emu-nogui build)")
        return 2
    video = args.video or ("Vulkan" if args.shots else "Null")
    failed = 0
    for script in args.scripts:
        user = args.user or Path(tempfile.mkdtemp(prefix="guar-dolphin-"))
        sd = prepare(user, args.pack, script, video)
        lines, done = run(args.dolphin, user, args.dol, args.timeout)
        bad = [line for line in lines if "FAILED" in line or "warn  screenshot:" in line]
        summary = next((line for line in lines if "done:" in line), "")
        ok = done and not bad and " 0 failed" in summary
        print(f"{script.name}: {'passed' if ok else 'FAILED'}")
        for line in lines:
            print(f"  {line}")
        if not done:
            print(f"  (it didn't finish in {args.timeout:.0f} s)")
        if args.shots:
            for target in save_shots(sd, args.shots / script.stem):
                print(f"  picture: {target}")
        failed += not ok
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

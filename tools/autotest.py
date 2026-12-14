"""Runs scripted test runs of the game in Dolphin, without the Wii.

Each script (scene/autotest.h: run, wait, view, stick, press, expect) goes
onto Dolphin's emulated SD card as guar/autotest.txt with a pack, the game
runs headless with no video, and its log (sent to Dolphin's output) is
read: every "expect" line logs ok or FAILED, and the run ends at "done".
A read or write Dolphin reports as invalid (the Wii would crash) fails it.
With --shots, Dolphin draws the game (Vulkan), and each "shot" line's
picture becomes a PNG named after its label.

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

DOLPHIN_INI = """[Core]
GFXBackend = {video}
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


def prepare(user: Path, pack: Path, script: Path, video: str) -> Path:
    """Dolphin's settings and its SD card; returns the card's guar folder."""
    (user / "Config").mkdir(parents=True, exist_ok=True)
    (user / "Config" / "Dolphin.ini").write_text(DOLPHIN_INI.format(video=video))
    (user / "Config" / "GFX.ini").write_text(GFX_INI)
    (user / "Config" / "Logger.ini").write_text(LOGGER_INI)
    sd = user / "Load" / "WiiSDSync" / "guar"
    if sd.exists():
        shutil.rmtree(sd)
    (sd / "data").mkdir(parents=True)
    shutil.copyfile(pack, sd / "data" / "guar.pak")
    shutil.copyfile(script, sd / "autotest.txt")
    return sd


def save_shots(logs: Path, out: Path) -> list[Path]:
    """The pictures in the card's logs folder as PNGs in out, named in
    order after their labels."""
    found = []
    pool = logs / shots.POOL
    if pool.is_file():
        data = pool.read_bytes()
        for start in range(0, len(data) - shots.SLOT_BYTES + 1, shots.SLOT_BYTES):
            if data[start : start + 4] == shots.MAGIC:
                found.append(data[start : start + shots.SLOT_BYTES])
    found += [p.read_bytes() for p in sorted(logs.glob("shot-*.gsh"))]
    saved = []
    for number, data in enumerate(found, 1):
        picture, label = shots.convert(data)
        name = re.sub(r"[^a-z0-9]+", "-", label.lower()).strip("-") or "shot"
        target = out / f"{number:02d}-{name}.png"
        out.mkdir(parents=True, exist_ok=True)
        target.write_bytes(picture)
        saved.append(target)
    return saved


def run(dolphin: str, user: Path, dol: Path, timeout: float) -> tuple[list[str], bool]:
    """The game's autotest lines (and warnings), and whether it got to "done"."""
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
            if "autotest:" in text or " warn " in text:
                lines.append(text)
            done = "autotest: done:" in text
    finally:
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
        if args.shots:  # room for the pictures, as `make sdlog` makes on the card
            wanted = sum(
                line.strip().startswith("shot ") for line in script.read_text().splitlines()
            )
            slots = max(wanted, shots.POOL_SLOTS)
            (sd / "logs").mkdir()
            (sd / "logs" / shots.POOL).write_bytes(bytes(shots.SLOT_BYTES * slots))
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
            for target in save_shots(sd / "logs", args.shots / script.stem):
                print(f"  picture: {target}")
        failed += not ok
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

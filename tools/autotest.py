"""Runs scripted test runs of the game in Dolphin, without the Wii.

Each script (scene/autotest.h: run, wait, view, stick, press, expect) goes
onto Dolphin's emulated SD card as guar/autotest.txt with a pack, the game
runs headless with no video, and its log (sent to Dolphin's output) is
read: every "expect" line logs ok or FAILED, and the run ends at "done".

Usage:
  python3 tools/autotest.py --dolphin PATH --pack guar.pak SCRIPT [SCRIPT...]

  --dolphin  a Dolphin built with ENABLE_NOGUI and ENABLE_HEADLESS
             (dolphin-emu-nogui), or $DOLPHIN_NOGUI
  --pack     the pack to test with (tests/game/make_world.py makes a
             made-up game for the scripts in tests/game/)
  --dol      the game (default: guar.dol)
  --user     Dolphin's user folder to use (default: a fresh one in /tmp)
  --timeout  seconds a script may take (default 120)

Exits 0 when every script ran to the end with nothing failed.
"""

import argparse
import os
import queue
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

DOLPHIN_INI = """[Core]
GFXBackend = Null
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

LOGGER_INI = """[Logs]
OSREPORT = True
OSREPORT_HLE = True
[Options]
Verbosity = 4
WriteToConsole = True
WriteToFile = False
"""


def prepare(user: Path, pack: Path, script: Path) -> None:
    (user / "Config").mkdir(parents=True, exist_ok=True)
    (user / "Config" / "Dolphin.ini").write_text(DOLPHIN_INI)
    (user / "Config" / "Logger.ini").write_text(LOGGER_INI)
    sd = user / "Load" / "WiiSDSync" / "guar"
    if sd.exists():
        shutil.rmtree(sd)
    (sd / "data").mkdir(parents=True)
    shutil.copyfile(pack, sd / "data" / "guar.pak")
    shutil.copyfile(script, sd / "autotest.txt")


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
            if "OSREPORT" not in line:
                continue
            text = line.split(": ", 1)[-1].strip()  # after Dolphin's prefix
            if "autotest:" in text or (" warn " in text and "a texture with no name" not in text):
                lines.append(text)
            done = "autotest: done:" in text
    finally:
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
    args = p.parse_args(argv)
    if not args.dolphin:
        print("no Dolphin: --dolphin PATH or DOLPHIN_NOGUI (a dolphin-emu-nogui build)")
        return 2
    failed = 0
    for script in args.scripts:
        user = args.user or Path(tempfile.mkdtemp(prefix="guar-dolphin-"))
        prepare(user, args.pack, script)
        lines, done = run(args.dolphin, user, args.dol, args.timeout)
        bad = [line for line in lines if "FAILED" in line]
        summary = next((line for line in lines if "done:" in line), "")
        ok = done and not bad and " 0 failed" in summary
        print(f"{script.name}: {'passed' if ok else 'FAILED'}")
        for line in lines:
            print(f"  {line}")
        if not done:
            print(f"  (it didn't finish in {args.timeout:.0f} s)")
        failed += not ok
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

"""Every interior (coc) or every exterior cell (coe) of the real game, in
Dolphin: does the player land standing? (docs/testing.md, "The real game,
in Claude's cloud sessions".)

A fall with nothing to land on leaves the player flying (Guar's safety net),
which carries over to the next place, so Dolphin is stopped at the first
failure and a fresh one goes on from the next place.

  python3 tests/realgame/sweep.py --pack build/realgame/recommended/guar.pak \
      --data "DATA FILES" interiors|exteriors [--start N] [--limit N]

Prints each place that fails (and why), then how many landed standing.
Exits 0 when all did.
"""

from __future__ import annotations

import argparse
import os
import re
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tools" / "converter"))
import autotest  # noqa: E402  (tools/autotest.py)
from esm import ContentFile  # noqa: E402
from loadorder import merge  # noqa: E402

MASTERS = ("Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm")
SCRIPT_LIMIT = 7900  # scene/autotest.c reads at most 8 KB


def places(data: Path, kind: str) -> list[str]:
    """The coc names of every interior, or the "x y" of every exterior cell."""
    world = merge([ContentFile.load(data / name) for name in MASTERS if (data / name).is_file()])
    if kind == "interiors":
        names = {c.header.string("NAME") or "" for k, c in world.cells.items() if k[1] == "int"}
        return sorted(names - {""}, key=str.lower)
    return [f"{x} {y}" for x, y in sorted({(k[2], k[3]) for k in world.cells if k[1] == "ext"})]


def command(kind: str, place: str) -> str:
    return f'run coc "{place}"' if kind == "interiors" else f"run coe {place}"


def run_batch(dolphin, pack, user, script, kind, timeout) -> tuple[list[str], str | None, str]:
    """Runs one script; returns (places that landed standing, the place that
    failed or None, why). Dolphin is stopped at the first failure."""
    autotest.prepare(user, pack, script, "Null")
    proc = subprocess.Popen(
        [dolphin, "-u", str(user), "-p", "headless", "-e", str(ROOT / "guar.dol")],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        errors="replace",
    )
    run_re = re.compile(r'autotest: run (?:coc "(.*)"|coe (-?\d+ -?\d+)) \(line')
    ok, current, fell, failed, why = [], None, "", None, ""
    deadline = time.monotonic() + timeout
    try:
        for line in proc.stdout:
            m = run_re.search(line)
            if m:
                current = m.group(1) if m.group(1) is not None else m.group(2)
            elif "player: fell" in line:
                fell = line.split("player: ", 1)[1].strip()
            elif "autotest: ok: standing" in line and current is not None:
                ok.append(current)
            elif "FAILED" in line and current is not None:
                failed, why = current, fell or line.split("autotest: ", 1)[-1].strip()
                break
            if "autotest: done:" in line or time.monotonic() > deadline:
                break
    finally:
        proc.send_signal(signal.SIGKILL)
        proc.wait()
    return ok, failed, why


def main(argv=None) -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("kind", choices=["interiors", "exteriors"])
    p.add_argument("--pack", type=Path, required=True)
    p.add_argument("--data", type=Path, required=True, help="the game's Data Files folder")
    p.add_argument("--dolphin", default=os.environ.get("DOLPHIN_NOGUI"))
    p.add_argument("--start", type=int, default=0, help="skip this many places")
    p.add_argument("--limit", type=int, help="at most this many places")
    p.add_argument("--timeout", type=float, default=1800.0, help="seconds a batch may take")
    args = p.parse_args(argv)
    if not args.dolphin:
        p.error("give --dolphin or set DOLPHIN_NOGUI (docs/testing.md)")
    todo = places(args.data, args.kind)[args.start :]
    if args.limit is not None:
        todo = todo[: args.limit]
    standing, failures = 0, []
    with tempfile.TemporaryDirectory(prefix="guar-sweep-") as tmp:
        script, user = Path(tmp) / "sweep.txt", Path(tmp) / "dolphin"
        i = 0
        while i < len(todo):
            batch, size = [], 0
            for place in todo[i:]:
                block = f"{command(args.kind, place)}\nwait loaded\nexpect standing\n"
                if batch and size + len(block) > SCRIPT_LIMIT:
                    break
                batch.append(block)
                size += len(block)
            script.write_text("".join(batch))
            ok, failed, why = run_batch(
                args.dolphin, args.pack, user, script, args.kind, args.timeout
            )
            standing += len(ok)
            if failed is not None:
                failures.append((failed, why))
                print(f"FAILED {failed}: {why}", flush=True)
                i = todo.index(failed, i) + 1
            elif len(ok) == len(batch):
                i += len(batch)
            else:  # stopped without a failure: a hang or a timeout
                stuck = todo[i + len(ok)]
                failures.append((stuck, "the run stopped here"))
                print(f"FAILED {stuck}: the run stopped here", flush=True)
                i += len(ok) + 1
    print(f"{standing} of {len(todo)} {args.kind} landed standing")
    return 0 if not failures else 1


if __name__ == "__main__":
    sys.exit(main())

"""Every interior (coc), every exterior cell (coe), or everywhere a door
leads (as going through it does), of the real game, in Dolphin: does the
player land standing? (docs/testing.md, "The real game, in Claude's cloud
sessions".)

A fall with nothing to land on leaves the player flying (Guar's safety net),
which carries over to the next place, so Dolphin is stopped at the first
failure and a fresh one goes on from the next place.

  python3 tests/realgame/sweep.py --pack build/realgame/recommended/guar.pak \
      --data "DATA FILES" interiors|exteriors|doors [--start N] [--limit N]

Prints each place that fails (and why), then how many landed standing.
Exits 0 when all did.
"""

from __future__ import annotations

import argparse
import math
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
import cells  # noqa: E402
from esm import ContentFile  # noqa: E402
from loadorder import merge  # noqa: E402

MASTERS = ("Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm")
SCRIPT_LIMIT = 7900  # scene/autotest.c reads at most 8 KB


def door_places(world) -> list[str]:
    """Where each door puts the player, as the console's PositionCell (inside)
    and Position (outside) take it: arriving either way is the same code. The
    markers OpenMW hides aren't doors."""
    found = {}
    for cell in world.cells.values():
        for ref in cell.refs.values():
            dest = cells._door_destination(ref)
            if dest is None or cells._ref_object(ref) in cells.HIDDEN_MARKERS:
                continue
            key, (x, y, z), turn = dest
            if key not in world.cells:
                continue
            at = f"{x:.3f} {y:.3f} {z:.3f} {math.degrees(turn):.0f}"
            name = world.cells[key].header.string("NAME") or ""
            place = f'PositionCell {at} "{name}"' if key[1] == "int" else f"Position {at}"
            found[place] = str(key), place
    return sorted(found, key=found.get)  # by cell, so that each is loaded once


def places(data: Path, kind: str) -> list[str]:
    """The coc names of every interior, the "x y" of every exterior cell, or
    where every door leads."""
    world = merge([ContentFile.load(data / name) for name in MASTERS if (data / name).is_file()])
    if kind == "doors":
        return door_places(world)
    if kind == "interiors":
        names = {c.header.string("NAME") or "" for k, c in world.cells.items() if k[1] == "int"}
        return sorted(names - {""}, key=str.lower)
    return [f"{x} {y}" for x, y in sorted({(k[2], k[3]) for k in world.cells if k[1] == "ext"})]


def command(kind: str, place: str) -> str:
    if kind == "doors":
        return f"run player->{place}"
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
    run_re = re.compile(
        r'autotest: run (?:coc "(.*)"|coe (-?\d+ -?\d+)|player->(Position.*)) \(line'
    )
    ok, current, fell, failed, why = [], None, "", None, ""
    deadline = time.monotonic() + timeout
    try:
        for line in proc.stdout:
            m = run_re.search(line)
            if m:
                current = next(g for g in m.groups() if g is not None)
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
    p.add_argument("kind", choices=["interiors", "exteriors", "doors"])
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

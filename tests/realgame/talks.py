"""Talks to people all over the real game, in Dolphin: is everyone who's
spoken to ready in good time, and has the log anything to complain of?
(docs/testing.md, "The real game, in Claude's cloud sessions".)

Picks places where three people or more are, by chance (the same ones for the
same --seed), and in each talks to five of them: a greeting, three topics or
answers, goodbye.

  python3 tests/realgame/talks.py --pack build/realgame/vanilla/guar.pak \
      --data "DATA FILES" [--places N] [--seed N] [--at-once N]

Prints how many talks there were, how long they took to be ready, which
functions their answers call that Guar hasn't, and the log's warnings. Exits
0 when there are none.
"""

from __future__ import annotations

import argparse
import os
import random
import re
import statistics
import sys
import tempfile
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tools" / "converter"))
import autotest  # noqa: E402  (tools/autotest.py)
import cells  # noqa: E402
from esm import ContentFile  # noqa: E402
from loadorder import merge  # noqa: E402

MASTERS = ("Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm")
PEOPLE, QUESTIONS = 5, 3  # in a place; of each
READY = re.compile(r"talk: talking to .* ready in (\d+) ms")
MISSING = re.compile(r"Guar doesn't have (\w+) yet: it goes on past it")


def crowded_places(data: Path) -> list[tuple[str, list[str]]]:
    """The interiors with three people or more: their names, and who's there."""
    world = merge([ContentFile.load(data / name) for name in MASTERS if (data / name).is_file()])
    places = []
    for key, cell in sorted(world.cells.items(), key=str):
        name = cell.header.string("NAME") or ""
        if key[1] != "int" or not name:
            continue
        there = [cells._ref_object(ref) for ref in cell.refs.values()]
        people = list(dict.fromkeys(o for o in there if world.get("NPC_", o) is not None))
        if len(people) >= 3:
            places.append((name, people))
    return places


def script_for(places: list[tuple[str, list[str]]]) -> str:
    lines = []
    for name, people in places:
        lines += [f'run coc "{name}"', "wait loaded", "wait 20"]
        for who in people[:PEOPLE]:
            lines += [f'run talk "{who}"', "wait 3"]
            lines += ["press activate", "wait 3", "press down"] * QUESTIONS
            lines += ["press back", "wait 2"] * 2  # an answer can want one more
        lines += ["run talk end", "wait 2"]  # there's no leaving a question unanswered
    return "\n".join([*lines, "exit"]) + "\n"


def talk(dolphin: str, pack: Path, places, timeout: float) -> tuple[str, bool]:
    """The whole log of a run through these places, with what Dolphin said of
    reads and writes the Wii would crash on, and whether it finished."""
    with tempfile.TemporaryDirectory(prefix="guar-talks-") as tmp:
        script, user = Path(tmp) / "talks.txt", Path(tmp) / "dolphin"
        script.write_text(script_for(places), encoding="cp1252")
        card = autotest.prepare(user, pack, script, "Null")
        lines, done = autotest.run(dolphin, user, ROOT / "guar.dol", timeout)
        log = card / "logs" / "guar.log"
        crashes = [f" error {line}" for line in lines if "FAILED: Dolphin" in line]
        said = log.read_text("cp1252") if log.is_file() else ""
        return "\n".join([said, *crashes]), done


def main(argv=None) -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--pack", type=Path, required=True)
    p.add_argument("--data", type=Path, required=True, help="the game's Data Files folder")
    p.add_argument("--dolphin", default=os.environ.get("DOLPHIN_NOGUI"))
    p.add_argument("--places", type=int, default=28)
    p.add_argument("--seed", type=int, default=1)
    p.add_argument("--at-once", type=int, default=4, help="Dolphins side by side")
    p.add_argument("--timeout", type=float, default=300.0, help="seconds one may take")
    args = p.parse_args(argv)
    if not args.dolphin:
        p.error("give --dolphin or set DOLPHIN_NOGUI (docs/testing.md)")
    everywhere = crowded_places(args.data)
    picked = random.Random(args.seed).sample(everywhere, min(args.places, len(everywhere)))
    shares = [s for s in (picked[i :: args.at_once] for i in range(args.at_once)) if s]
    with ThreadPoolExecutor(len(shares)) as pool:
        runs = list(pool.map(lambda s: talk(args.dolphin, args.pack, s, args.timeout), shares))
    logs = "\n".join(log for log, _done in runs)
    took = [int(ms) for ms in READY.findall(logs)]
    missing = Counter(MISSING.findall(logs))
    warnings = [w for w in logs.splitlines() if " warn " in w or " error " in w]
    # Scripts that stop at a function that's still to come: `guarconv scripts check` counts those.
    warnings = [w for w in warnings if "Guar doesn't have" not in w]
    unfinished = sum(not done for _log, done in runs)
    if took:
        print(
            f"{len(took)} talks in {len(picked)} places: ready in {statistics.median(took):.0f} ms "
            f"(median), {max(took)} at most"
        )
    if missing:
        print("not in Guar yet:", ", ".join(f"{name} ({n})" for name, n in missing.most_common()))
    for line in warnings:
        print(line)
    if unfinished:
        print(f"{unfinished} of {len(runs)} runs didn't finish")
    return 0 if took and not warnings and not unfinished else 1


if __name__ == "__main__":
    sys.exit(main())

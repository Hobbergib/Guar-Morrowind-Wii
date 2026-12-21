"""Screenshots from the Wii: from the card's guar/screenshots to the PC.

The engine (gfx/screenshot.c) saves each as a PNG of its own,
guar/screenshots/shot-NNN.png, with why it was taken (`shot`, `F12`, where
`perf` measured) as its "Description" text, so they open anywhere as they
are. This moves them into a folder on the PC, numbered on from those
already there (the Wii starts at shot-001 again once they're gone), and
prints each one's description. It also removes guar/logs/shots.bin, which
builds before the PNGs saved raw pictures into.

    python3 tools/converter/shots.py <card>/guar <folder>

Pictures of the game are made from its data: the folder is git-ignored.
"""

from __future__ import annotations

import argparse
import shutil
import struct
import sys
from pathlib import Path

FOLDER = "screenshots"
OLD_POOL = Path("logs") / "shots.bin"


def description(png: bytes) -> str:
    """A PNG's "Description" text, or ""."""
    pos = 8
    while pos + 8 <= len(png):
        (length,) = struct.unpack_from(">I", png, pos)
        kind, body = png[pos + 4 : pos + 8], png[pos + 8 : pos + 8 + length]
        if kind == b"tEXt" and body.startswith(b"Description\0"):
            return body[12:].decode("latin-1")
        if kind in (b"IDAT", b"IEND"):
            break
        pos += 12 + length
    return ""


def on_card(guar: Path) -> list[Path]:
    """The card's screenshots, oldest first."""
    folder = guar / FOLDER
    return sorted(folder.glob("shot-*.png")) if folder.is_dir() else []


def _next_name(out: Path) -> Path:
    """The next shot-NNN.png after those already in out."""
    numbers = [int(p.stem[5:]) for p in out.glob("shot-*.png") if p.stem[5:].isdigit()]
    return out / f"shot-{max(numbers, default=0) + 1:03d}.png"


def fetch(guar: Path, out: Path) -> int:
    """Moves every screenshot on the card into out; returns how many."""
    done = 0
    for shot in on_card(guar):
        label = description(shot.read_bytes())
        out.mkdir(parents=True, exist_ok=True)
        target = _next_name(out)
        shutil.move(shot, target)
        print(f"Screenshot: {target}" + (f"  ({label})" if label else ""))
        done += 1
    old = guar / OLD_POOL
    if old.is_file():
        old.unlink()
        print(f"Removed {old} (older builds' screenshots; they're PNG files now)")
    return done


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("guar", type=Path, help="the card's guar folder")
    parser.add_argument("out", type=Path, help="where the PNGs go")
    args = parser.parse_args(argv)
    if args.guar.is_dir():
        fetch(args.guar, args.out)
    return 0


if __name__ == "__main__":
    sys.exit(main())

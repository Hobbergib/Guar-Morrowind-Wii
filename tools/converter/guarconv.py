#!/usr/bin/env python3
"""guarconv - offline converter from Morrowind data to Guar's Wii formats.

Right now it only inspects BSA archives. Conversion stages (textures to CMPR,
meshes to display lists, audio to DSP ADPCM, cell packing) get added here as
subcommands as the engine grows.

Examples:
    python tools/converter/guarconv.py bsa list  gamedata/Morrowind.bsa --ext .nif
    python tools/converter/guarconv.py bsa stats gamedata/Morrowind.bsa
    python tools/converter/guarconv.py bsa extract gamedata/Morrowind.bsa \\
        "meshes\\f\\flora_tree_ai_01.nif" out.nif
"""

from __future__ import annotations

import argparse
import sys
from collections import defaultdict
from pathlib import Path, PureWindowsPath

sys.path.insert(0, str(Path(__file__).resolve().parent))

from bsa import BsaArchive, BsaError  # noqa: E402


def human_size(n: float) -> str:
    for unit in ("B", "KB", "MB", "GB"):
        if n < 1024 or unit == "GB":
            return f"{n:.1f} {unit}" if unit != "B" else f"{int(n)} B"
        n /= 1024
    return f"{n:.1f} GB"


def cmd_bsa_list(args: argparse.Namespace) -> int:
    archive = BsaArchive(args.archive)
    ext = args.ext.lower() if args.ext else None
    for entry in archive:
        if ext and not entry.name.endswith(ext):
            continue
        print(f"{entry.size:>10}  {entry.name}")
    return 0


def cmd_bsa_stats(args: argparse.Namespace) -> int:
    archive = BsaArchive(args.archive)
    counts: dict[str, int] = defaultdict(int)
    sizes: dict[str, int] = defaultdict(int)
    for entry in archive:
        ext = PureWindowsPath(entry.name).suffix or "(none)"
        counts[ext] += 1
        sizes[ext] += entry.size

    total = sum(sizes.values())
    print(f"{args.archive}: {len(archive)} files, {human_size(total)}")
    for ext in sorted(sizes, key=sizes.get, reverse=True):
        print(f"  {ext:<8} {counts[ext]:>7} files  {human_size(sizes[ext]):>10}")
    return 0


def cmd_bsa_extract(args: argparse.Namespace) -> int:
    archive = BsaArchive(args.archive)
    entry = archive.find(args.name)
    if entry is None:
        print(f"not found: {args.name}", file=sys.stderr)
        return 1
    out = Path(args.output)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(archive.read(entry))
    print(f"wrote {out} ({human_size(entry.size)})")
    return 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(prog="guarconv", description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="command", required=True)

    bsa = sub.add_parser("bsa", help="inspect BSA archives")
    bsa_sub = bsa.add_subparsers(dest="bsa_command", required=True)

    p = bsa_sub.add_parser("list", help="list files in an archive")
    p.add_argument("archive")
    p.add_argument("--ext", help="only show files with this extension, e.g. .nif")
    p.set_defaults(func=cmd_bsa_list)

    p = bsa_sub.add_parser("stats", help="file counts and sizes by extension")
    p.add_argument("archive")
    p.set_defaults(func=cmd_bsa_stats)

    p = bsa_sub.add_parser("extract", help="extract one file")
    p.add_argument("archive")
    p.add_argument("name", help="path inside the archive (case-insensitive, / or \\)")
    p.add_argument("output")
    p.set_defaults(func=cmd_bsa_extract)

    return parser


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    try:
        return args.func(args)
    except (BsaError, OSError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())

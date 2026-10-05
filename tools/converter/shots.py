"""Screenshots from the Wii: from the card's guar/logs to PNGs.

The engine (gfx/screenshot.c) writes the TV picture as it is: a 16-byte
header (b"GSHT", width, height, flags, label length, byte count;
big-endian; flag 1 = widescreen), YUV 4:2:2 rows with each pair of pixels
as Y0 Cb Y1 Cr, then the label (why it was taken). They go into the slots
of logs/shots.bin, which this makes (overwriting a file in place is fast
on the Wii; making new files on a USB stick took seconds), or into
logs/shot-NNN.gsh files when there's no shots.bin yet.

This turns each into an RGB PNG (widescreen ones stretched to 16:9),
then empties its slot or removes its file, and makes shots.bin if it's
missing.

    python3 tools/converter/shots.py <card>/guar/logs <folder>

Pictures of the game are made from its data: the folder is git-ignored.
"""

from __future__ import annotations

import argparse
import struct
import sys
import zlib
from pathlib import Path

HEADER = struct.Struct(">4sHHHHI")
MAGIC = b"GSHT"
FLAG_WIDESCREEN = 1
POOL = "shots.bin"
SLOT_BYTES = 768 * 1024  # as SLOT_BYTES in gfx/screenshot.c
POOL_SLOTS = 16


def _clamp(v: float) -> int:
    return 0 if v < 0 else 255 if v > 255 else int(v + 0.5)


def yuv422_to_rgb(data: bytes, width: int, height: int) -> list[bytearray]:
    """Rows of RGB bytes from Y0 Cb Y1 Cr pixel pairs (BT.601, video range)."""
    rows = []
    stride = width * 2
    for y in range(height):
        src = data[y * stride : (y + 1) * stride]
        row = bytearray(width * 3)
        o = 0
        for i in range(0, stride, 4):
            y0, cb, y1, cr = src[i], src[i + 1], src[i + 2], src[i + 3]
            u, v = cb - 128, cr - 128
            r_add, g_add, b_add = 1.596 * v, -0.391 * u - 0.813 * v, 2.018 * u
            for luma in (y0, y1):
                c = 1.164 * (luma - 16)
                row[o] = _clamp(c + r_add)
                row[o + 1] = _clamp(c + g_add)
                row[o + 2] = _clamp(c + b_add)
                o += 3
        rows.append(row)
    return rows


def stretch(rows: list[bytearray], width: int, new_width: int) -> list[bytearray]:
    """Each row resized to new_width pixels (nearest)."""
    pick = [x * width // new_width for x in range(new_width)]
    out = []
    for row in rows:
        new = bytearray(new_width * 3)
        for x, sx in enumerate(pick):
            new[x * 3 : x * 3 + 3] = row[sx * 3 : sx * 3 + 3]
        out.append(new)
    return out


def png(rows: list[bytearray], width: int) -> bytes:
    def chunk(kind: bytes, body: bytes) -> bytes:
        return (
            struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
        )

    raw = b"".join(b"\0" + bytes(row) for row in rows)
    ihdr = struct.pack(">IIBBBBB", width, len(rows), 8, 2, 0, 0, 0)
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", ihdr)
        + chunk(b"IDAT", zlib.compress(raw, 6))
        + chunk(b"IEND", b"")
    )


def convert(data: bytes) -> tuple[bytes, str]:
    """A screenshot's bytes (a .gsh file or a slot) to a PNG's, and its label."""
    if len(data) < HEADER.size:
        raise ValueError("too short for a screenshot")
    magic, width, height, flags, label_len, size = HEADER.unpack_from(data)
    end = HEADER.size + size
    if magic != MAGIC or width % 2 or size != width * height * 2 or len(data) < end + label_len:
        raise ValueError("not a whole screenshot")
    label = data[end : end + label_len].decode("utf-8", "replace")
    rows = yuv422_to_rgb(data[HEADER.size : end], width, height)
    if flags & FLAG_WIDESCREEN:
        new_width = (width * 4 + 1) // 3  # 4:3 pixels shown 16:9
        rows = stretch(rows, width, new_width)
        width = new_width
    return png(rows, width), label


def _next_name(out: Path) -> Path:
    """The next shot-NNN.png after those already in out."""
    numbers = [int(p.stem[5:]) for p in out.glob("shot-*.png") if p.stem[5:].isdigit()]
    return out / f"shot-{max(numbers, default=0) + 1:03d}.png"


def _save(out: Path, picture: bytes, label: str) -> None:
    target = _next_name(out)
    target.write_bytes(picture)
    print(f"Screenshot: {target}" + (f"  ({label})" if label else ""))


def fetch(logs: Path, out: Path) -> int:
    """Converts every screenshot in logs into out, oldest first, and empties
    their slots or removes their files; makes the pool if it's missing.
    Returns how many."""
    done = 0
    pool = logs / POOL
    if pool.is_file():
        with pool.open("r+b") as f:
            data = f.read()
            for slot in range(len(data) // SLOT_BYTES):
                start = slot * SLOT_BYTES
                if data[start : start + 4] != MAGIC:
                    continue
                try:
                    picture, label = convert(data[start : start + SLOT_BYTES])
                except ValueError as e:
                    print(f"{POOL} picture {slot + 1}: {e}; emptied")
                else:
                    out.mkdir(parents=True, exist_ok=True)
                    _save(out, picture, label)
                    done += 1
                f.seek(start)
                f.write(bytes(HEADER.size))
    for shot in sorted(logs.glob("shot-*.gsh")):
        try:
            picture, label = convert(shot.read_bytes())
        except ValueError as e:
            print(f"{shot.name}: {e}; left on the card")
            continue
        out.mkdir(parents=True, exist_ok=True)
        _save(out, picture, label)
        shot.unlink()
        done += 1
    if not pool.exists():
        with pool.open("wb") as f:
            for _ in range(POOL_SLOTS):  # written out: FAT files can't have holes
                f.write(bytes(SLOT_BYTES))
        print(f"Made {pool} ({POOL_SLOTS} pictures' room; the Wii saves into it quickly)")
    return done


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("logs", type=Path, help="the card's guar/logs folder")
    parser.add_argument("out", type=Path, help="where the PNGs go")
    args = parser.parse_args(argv)
    if args.logs.is_dir():
        fetch(args.logs, args.out)
    return 0


if __name__ == "__main__":
    sys.exit(main())

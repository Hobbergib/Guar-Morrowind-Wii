"""Screenshots from the Wii: logs/shot-NNN.gsh on the card, to PNGs.

The engine (gfx/screenshot.c) writes the TV picture as it is: a 16-byte
header (b"GSHT", width, height, flags, byte count; big-endian; flag 1 =
widescreen) and YUV 4:2:2 rows, each pair of pixels as Y0 Cb Y1 Cr. This
turns each into an RGB PNG (widescreen ones stretched to 16:9) and removes
the original from the card, so the Wii can reuse its number.

    python3 tools/converter/shots.py <card>/guar/logs <folder>

Pictures of the game are made from its data: the folder is git-ignored.
"""

import argparse
import struct
import sys
import zlib
from pathlib import Path

HEADER = struct.Struct(">4sHHHHI")
MAGIC = b"GSHT"
FLAG_WIDESCREEN = 1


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


def convert(data: bytes) -> bytes:
    """A .gsh file's bytes to a PNG's."""
    if len(data) < HEADER.size:
        raise ValueError("too short for a screenshot")
    magic, width, height, flags, _, size = HEADER.unpack_from(data)
    if magic != MAGIC or width % 2 or size != width * height * 2 or len(data) < HEADER.size + size:
        raise ValueError("not a whole screenshot")
    rows = yuv422_to_rgb(data[HEADER.size : HEADER.size + size], width, height)
    if flags & FLAG_WIDESCREEN:
        new_width = (width * 4 + 1) // 3  # 4:3 pixels shown 16:9
        rows = stretch(rows, width, new_width)
        width = new_width
    return png(rows, width)


def fetch(logs: Path, out: Path) -> int:
    """Converts every shot in logs into out; returns how many."""
    shots = sorted(logs.glob("shot-*.gsh"))
    if not shots:
        return 0
    out.mkdir(parents=True, exist_ok=True)
    done = 0
    for shot in shots:
        try:
            picture = convert(shot.read_bytes())
        except ValueError as e:
            print(f"{shot.name}: {e}; left on the card")
            continue
        target = out / (shot.stem + ".png")
        n = 2
        while target.exists():  # an earlier run's picture with the same number
            target = out / f"{shot.stem}-{n}.png"
            n += 1
        target.write_bytes(picture)
        shot.unlink()
        print(f"Screenshot: {target}")
        done += 1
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

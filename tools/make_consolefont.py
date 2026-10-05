"""Bakes the console's font texture: source/gfx/consolefont.c.

Go Mono Bold (the Go project's monospace font, BSD-licensed: docs/licenses/
GoFont.txt) rendered anti-aliased at 12 pixels into 8 x 16 cells, printable
ASCII, with a shadow one texel right and down, as GX's IA4 texture (4-bit
intensity and alpha, tiled in 8 x 4 blocks), 128 x 128 texels. The engine
uses the bytes as they are (gfx/debugtext.c).

Bold, because the regular weight's one-pixel strokes broke up on a TV
(interlaced, through an analog-to-HDMI adapter).

Needs Pillow. The font isn't in the repository; get it from
https://raw.githubusercontent.com/golang/image/master/font/gofont/ttfs/Go-Mono-Bold.ttf

    python3 tools/make_consolefont.py Go-Mono-Bold.ttf
"""

import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

SIZE = 12  # pixels: an 8-pixel cell fits its 7.2-pixel advance
CELL_W, CELL_H = 8, 16
COLUMNS, ROWS = 16, 8
WIDTH, HEIGHT = CELL_W * COLUMNS, CELL_H * ROWS
FIRST, COUNT = 0x20, 95
SHADOW = 0.75  # the shadow's opacity
OUT = Path(__file__).resolve().parents[1] / "source" / "gfx" / "consolefont.c"


def coverage(font_path: str) -> list[list[float]]:
    """Each texel's glyph coverage, 0-1."""
    font = ImageFont.truetype(font_path, SIZE)
    image = Image.new("L", (WIDTH, HEIGHT), 0)
    draw = ImageDraw.Draw(image)
    for i in range(COUNT):
        x, y = (i % COLUMNS) * CELL_W, (i // COLUMNS) * CELL_H
        draw.text((x, y), chr(FIRST + i), font=font, fill=255)
    return [[image.getpixel((x, y)) / 255 for x in range(WIDTH)] for y in range(HEIGHT)]


def texel(glyph: float, shadow: float) -> int:
    """White glyph over its black shadow, as IA4: alpha high, intensity low."""
    alpha = glyph + shadow * (1 - glyph)
    intensity = glyph / alpha if alpha > 0 else 0
    return round(alpha * 15) << 4 | round(intensity * 15)


def ia4(cov: list[list[float]]) -> bytes:
    def at(x: int, y: int) -> float:
        # Within the same cell only, so one glyph's shadow never shows in another's.
        if x < 0 or y < 0 or x // CELL_W != (x + 1) // CELL_W or y // CELL_H != (y + 1) // CELL_H:
            return 0.0
        return cov[y][x]

    out = bytearray()
    for by in range(0, HEIGHT, 4):
        for bx in range(0, WIDTH, 8):
            for y in range(by, by + 4):
                for x in range(bx, bx + 8):
                    out.append(texel(cov[y][x], SHADOW * at(x - 1, y - 1)))
    return bytes(out)


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 1
    data = ia4(coverage(sys.argv[1]))
    lines = [
        "/*",
        " * consolefont.c - the console's font texture, made by",
        " * tools/make_consolefont.py: Go Mono Bold (BSD-licensed, see",
        " * docs/licenses/GoFont.txt) at 12 pixels in 8 x 16 cells, printable",
        " * ASCII, with a shadow, as a 128 x 128 IA4 texture. Don't edit by hand.",
        " */",
        '#include "gfx/debugtext.h"',
        "",
        "/* clang-format off */",
        f"const u8 k_consolefont[{len(data)}] ATTRIBUTE_ALIGN(32) = {{",
    ]
    for i in range(0, len(data), 16):
        lines.append("    " + ", ".join(f"0x{b:02x}" for b in data[i : i + 16]) + ",")
    lines += ["};", "/* clang-format on */", ""]
    OUT.write_text("\n".join(lines))
    print(f"wrote {OUT} ({len(data)} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())

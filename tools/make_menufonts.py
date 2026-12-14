"""Bakes the free menu fonts: tools/converter/menufonts/*.gfn.

The Options menu offers a choice of font for the menus' text (a Wii-specific
choice: some of the game's fonts have strokes too thin for a TV). Three of
the choices are the game's own fonts, which the converter builds from the
player's data; these three are free fonts under the SIL Open Font License
(docs/licenses/OFL.txt), drawn anti-aliased into a texture as a .fnt and .tex
would hold them, then built like the game's (tools/converter/font.py, tight:
the line cut to the letters). The converter copies the .gfn files into the
pack as fonts/menu/<name>.gfn.

Their pixel sizes give each about Magic Cards' height of capital letters
(12 pixels), so a choice changes the look, not the size, as far as fonts
allow.

Needs Pillow. The fonts aren't in the repository; get them from
https://github.com/google/fonts (ofl/alegreyasans, ofl/firasans,
ofl/montserrat):

    python3 tools/make_menufonts.py FONT_DIR
"""

import math
import struct
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent / "converter"))
import font  # noqa: E402

OUT = Path(__file__).resolve().parent / "converter" / "menufonts"
TEX_SIZE = 512

# Pack name, file, pixel size, and the weight for a variable font.
FONTS = [
    ("alegreya", "AlegreyaSans-Medium.ttf", 19, None),
    ("fira", "FiraSans-Medium.ttf", 17, None),
    ("montserrat", "Montserrat.ttf", 16, 600),
]


def bake(path: Path, pixels: int, weight: int | None) -> tuple[bytes, bytes]:
    """A .fnt and .tex for a TrueType font: each Windows-1252 character in
    its own cell, a cell as tall as the font's line."""
    face = ImageFont.truetype(str(path), pixels)
    if weight:
        face.set_variation_by_axes([weight])
    ascent, descent = face.getmetrics()
    cell_h = ascent + descent
    image = Image.new("RGBA", (TEX_SIZE, TEX_SIZE), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)
    x = y = 1
    glyphs = []
    for byte in range(256):
        try:
            char = bytes([byte]).decode("cp1252")
        except UnicodeDecodeError:
            char = None
        if char is None or byte < 32 or byte == 127:
            glyphs.append((0.0,) * 14)
            continue
        advance = face.getlength(char)
        left, _top, right, _bottom = face.getbbox(char, anchor="la")
        kern_left = float(min(0, left))
        w = max(1, math.ceil(max(advance, right)) - int(kern_left))
        if x + w + 1 > TEX_SIZE:
            x, y = 1, y + cell_h + 1
        if y + cell_h + 1 > TEX_SIZE:
            raise SystemExit(f"{path.name} at {pixels}: the glyphs don't fit {TEX_SIZE} square")
        draw.text((x - kern_left, y), char, font=face, fill=(255, 255, 255, 255), anchor="la")
        u0, v0 = x / TEX_SIZE, y / TEX_SIZE
        u1, v1 = (x + w) / TEX_SIZE, (y + cell_h) / TEX_SIZE
        kern_right = advance - w - kern_left
        glyphs.append(
            (0.0, u0, v0, u1, v0, u0, v1, u1, v1, float(w), float(cell_h), kern_left, kern_right)
            + (float(cell_h),)
        )
        x += w + 1
    header = struct.pack("<fii", float(cell_h), 1, 1) + path.stem.encode().ljust(284, b"\0")
    fnt = header + b"".join(struct.pack("<f8f5f", *g) for g in glyphs)
    tex = struct.pack("<ii", TEX_SIZE, TEX_SIZE) + image.tobytes()
    return fnt, tex


def main() -> None:
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    src = Path(sys.argv[1])
    OUT.mkdir(exist_ok=True)
    for name, file, pixels, weight in FONTS:
        fnt, tex = bake(src / file, pixels, weight)
        gfn, info = font.build_gfn(fnt, tex, tight=True)
        (OUT / f"{name}.gfn").write_bytes(gfn)
        print(f"{name}.gfn: {file} at {pixels} px, line {info['size']:g}, {len(gfn)} bytes")


if __name__ == "__main__":
    main()

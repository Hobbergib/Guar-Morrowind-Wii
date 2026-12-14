"""Bakes OpenMW's free stand-in font: tools/converter/fallbackfonts/standin.gfn.

OpenMW draws its text in MysticCards (SIL Open Font License 1.1,
docs/licenses/OFL.txt) when the game's own font, Morrowind.ini's
Fonts:Font 0, isn't in the data (components/fontloader/fontloader.cpp,
FontLoader::loadFonts). The converter does the same: with no game font,
the pack's fonts/default.gfn is this file.

The font is drawn as MyGUI's ResourceTrueTypeFont draws it for OpenMW,
with FreeType:

* files/data/fonts/MysticCards.omwfont: Resolution 70, Antialias false,
  SubstituteCode 95 ("_"), and its Codes; OpenMW adds Size 16 (settings'
  "font size") and leaves the resolution at 70 at a scaling factor of 1.
* The size is set with FT_Set_Char_Size(16 * 64, 0, 70, 70); the line is
  the font's ascent plus descent, each the largest of the face's and the
  OS/2 table's two (initialiseFreeType).
* Each glyph: FT_LOAD_DEFAULT (native hinting), rendered
  FT_RENDER_MODE_NORMAL; with Antialias false MyGUI writes white with the
  coverage for alpha. Its width and height are the bitmap's, the advance
  advance.x / 64, the bearing horiBearingX / 64 and ascent - horiBearingY / 64
  (createFaceGlyphInfo).
* A Windows-1252 character outside the Codes, or that the font lacks,
  shows the substitute; the space is always there. Kerning pairs aren't
  kept (the .gfn has none).

The .gfn isn't "tight" like the menu fonts: it stands in for the game's
font, which isn't either.

Needs freetype-py (pip install freetype-py). MysticCards.ttf is in OpenMW's
repository (files/data/fonts/):

    python3 tools/make_fallbackfont.py MysticCards.ttf
"""

import struct
import sys
from pathlib import Path

import freetype

sys.path.insert(0, str(Path(__file__).resolve().parent / "converter"))
import font  # noqa: E402

OUT = Path(__file__).resolve().parent / "converter" / "fallbackfonts" / "standin.gfn"
TEX_SIZE = 256
SIZE = 16  # settings-default.cfg [GUI] font size
RESOLUTION = 70  # MysticCards.omwfont
SUBSTITUTE = 95  # MysticCards.omwfont's SubstituteCode
CODES = [
    (33, 126),
    (160, 161),
    (173, 173),
    (175, 177),
    (180, 180),
    (191, 382),
    (711, 711),
    (1025, 1025),
    (1040, 1103),
    (1105, 1105),
    (7838, 7838),
    (8208, 8212),
    (8216, 8217),
    (8220, 8221),
    (8228, 8230),
]


def in_codes(code: int) -> bool:
    return code == 32 or any(lo <= code <= hi for lo, hi in CODES)


def os2_metrics(data: bytes) -> tuple[int, int, int, int]:
    """The OS/2 table's usWinAscent, usWinDescent, sTypoAscender and
    sTypoDescender, read from the font file (freetype-py doesn't give
    FT_Get_Sfnt_Table's)."""
    count = struct.unpack_from(">H", data, 4)[0]
    for i in range(count):
        tag, _sum, offset, _length = struct.unpack_from(">4sIII", data, 12 + 16 * i)
        if tag == b"OS/2":
            typo_asc, typo_desc = struct.unpack_from(">hh", data, offset + 68)
            win_asc, win_desc = struct.unpack_from(">HH", data, offset + 74)
            return win_asc, win_desc, typo_asc, typo_desc
    raise SystemExit("the font has no OS/2 table")


def bake(path: Path) -> tuple[bytes, bytes]:
    face = freetype.Face(str(path))
    face.set_char_size(SIZE * 64, 0, RESOLUTION, RESOLUTION)
    metrics = face.size
    ascent = metrics.ascender >> 6
    descent = -metrics.descender >> 6
    win_asc, win_desc, typo_asc, typo_desc = os2_metrics(path.read_bytes())
    ppem, units = metrics.y_ppem, face.units_per_EM
    # C's integer division, as MyGUI's (toward zero)
    ascent = max(ascent, int(win_asc * ppem / units), int(typo_asc * ppem / units))
    descent = max(descent, int(win_desc * ppem / units), int(-typo_desc * ppem / units))
    line = ascent + descent

    rgba = bytearray(TEX_SIZE * TEX_SIZE * 4)
    x = y = 1
    row_h = 0

    def glyph_for(code: int) -> tuple[float, ...]:
        nonlocal x, y, row_h
        face.load_char(code, freetype.FT_LOAD_DEFAULT)
        slot = face.glyph
        slot.render(freetype.FT_RENDER_MODE_NORMAL)
        bitmap = slot.bitmap
        w, h = bitmap.width, bitmap.rows
        if x + w + 1 > TEX_SIZE:
            x, y, row_h = 1, y + row_h + 1, 0
        if y + h + 1 > TEX_SIZE:
            raise SystemExit(f"the glyphs don't fit {TEX_SIZE} square")
        for row in range(h):
            for col in range(w):
                a = bitmap.buffer[row * bitmap.pitch + col]
                rgba[
                    ((y + row) * TEX_SIZE + x + col) * 4 : ((y + row) * TEX_SIZE + x + col + 1) * 4
                ] = bytes((255, 255, 255, a))
        u0, v0, u1, v1 = x / TEX_SIZE, y / TEX_SIZE, (x + w) / TEX_SIZE, (y + h) / TEX_SIZE
        advance = slot.advance.x / 64.0
        bearing_x = slot.metrics.horiBearingX / 64.0
        bearing_y = ascent - slot.metrics.horiBearingY / 64.0
        x += w + 1
        row_h = max(row_h, h)
        # A .fnt glyph: kerning left is the bearing, kerning right what's left
        # of the advance, and the ascent the line less the bearing y.
        return (
            0.0,
            u0,
            v0,
            u1,
            v0,
            u0,
            v1,
            u1,
            v1,
            float(w),
            float(h),
            bearing_x,
            advance - w - bearing_x,
        ) + (float(line) - bearing_y,)

    substitute = glyph_for(SUBSTITUTE)
    glyphs = []
    for byte in range(256):
        try:
            code = ord(bytes([byte]).decode("cp1252"))
        except UnicodeDecodeError:
            code = None
        if byte < 32 or byte == 127:
            glyphs.append((0.0,) * 14)
        elif code is None or not in_codes(code) or face.get_char_index(code) == 0:
            glyphs.append(substitute)
        elif code == SUBSTITUTE:
            glyphs.append(substitute)
        else:
            glyphs.append(glyph_for(code))
    header = struct.pack("<fii", float(line), 1, 1) + b"standin".ljust(284, b"\0")
    fnt = header + b"".join(struct.pack("<f8f5f", *g) for g in glyphs)
    tex = struct.pack("<ii", TEX_SIZE, TEX_SIZE) + bytes(rgba)
    return fnt, tex


def main() -> None:
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    fnt, tex = bake(Path(sys.argv[1]))
    gfn, info = font.build_gfn(fnt, tex, stand_ins=False)
    OUT.parent.mkdir(exist_ok=True)
    OUT.write_bytes(gfn)
    print(f"{OUT.name}: line {info['size']:g}, {info['glyphs']} glyphs, {len(gfn)} bytes")


if __name__ == "__main__":
    main()

"""The game's own bitmap fonts, for the Wii's text: fonts/*.gfn in the pack.

OpenMW draws its interface with the font Morrowind.ini names (Fallback
Fonts_Font_0, "magic_cards_regular" in the game's .ini; Fonts_Font_2,
"daedric_font", for scrolls): Data Files/Fonts/<name>.fnt, a table of 256
glyphs, and <name>.tex, its texture (Gui::FontLoader::loadBitmapFont). Its
own free fonts (MysticCards, DemonicLetters) are only for installs without
them, and every copy of the game has them, so the converter takes the game's
and the Wii has no TrueType renderer.

The .fnt (little-endian): the font's size (f32), two ints that are 1, the
texture's name (284 bytes, NUL-padded), then 256 glyphs of 4 + 4x8 + 5x4
bytes: an unused float, the corners' texture coordinates (top left, top
right, bottom left, bottom right; 0 to 1), then width, height, kerning left,
kerning right and ascent. The .tex: width and height (ints), then RGBA rows,
top first.

What a glyph becomes, as MyGUI lays it out (ResourceManualFont, TextView):
its texture rectangle is (top left x * width, top left y * height) to (top
right x * width, bottom left y * height); it's drawn at the pen plus its
bearing (kerning left, size - ascent) at its size (width and height, cut to
whole pixels), and the pen moves on by the bearing plus the advance (width
plus kerning right).

Glyph i is the byte i of Windows-1252 text (ToUTF8), which is what the
game's files hold, so the Wii looks glyphs up by byte. OpenMW also lets
glyphs stand in for characters Morrowind's fonts lack (the table below,
from loadBitmapFont), but MyGUI keeps the first glyph given for a character
(std::map::emplace), and the font's own glyphs are given first, in order:
so a stand-in only wins when its glyph comes before the character's own
(‘ shows as ', but ‡ keeps its own glyph, not ╫), and the "omitted" ones
are shown as they are. The converter applies that once, so each of the 256
entries is the glyph the Wii draws for that byte.

The texture becomes an IA4 atlas (4-bit intensity and alpha, a byte a
texel): only the glyphs' rectangles, packed in rows, a texel apart.
docs/formats.md has the .gfn layout.

Menu fonts (fonts/menu/*.gfn, a Wii-specific choice in Options) are built
"tight": each font's line is cut to its letters' ink, from the top of the
tallest letter or digit to the bottom of the lowest descender, plus a
texel above and below, and its glyphs move up to match. The game's fonts
leave different room above and below their letters (Century Gothic sits
two pixels lower in its line than Magic Cards), so without this the same
layout would put each font's text at a different height; with it, a line's
box is where its letters are, and centring a box centres the text.
"""

from __future__ import annotations

import math
import re
import struct
from dataclasses import dataclass
from pathlib import Path

MAGIC = b"GFNT"
VERSION = 1
GX_TF_IA4 = 0x02
HEADER_SIZE = 32
GLYPH_SIZE = 32
GLYPHS = 256
FNT_GLYPH = struct.Struct("<f8f5f")  # unused, 4 corners, w, h, kern l, kern r, ascent
FNT_HEADER = 4 + 4 + 4 + 284
FNT_SIZE = FNT_HEADER + GLYPHS * FNT_GLYPH.size
MAX_ATLAS = 1024  # GX's largest texture side
CURSOR = 124  # "|", OpenMW's text cursor (FontCodeType::Cursor)

# Pack names, by OpenMW's font id, and the fallback key that names each.
FONTS = {"fonts/default.gfn": "Fonts_Font_0", "fonts/scroll.gfn": "Fonts_Font_2"}

# The menu fonts from the game's data: pack name, and the .fnt's name (every
# copy of the game has these). The free ones are baked by
# tools/make_menufonts.py into tools/converter/menufonts/.
MENU_FONTS = {
    "fonts/menu/magiccards.gfn": "magic_cards_regular",
    "fonts/menu/gothic.gfn": "century_gothic_font_regular",
    "fonts/menu/gothiclarge.gfn": "century_gothic_big",
}
MENU_FONT_DIR = Path(__file__).resolve().parent / "menufonts"
# OpenMW's free font for a missing Fonts:Font 0 (FontLoader::loadFonts),
# baked by tools/make_fallbackfont.py.
STAND_IN_FONT = Path(__file__).resolve().parent / "fallbackfonts" / "standin.gfn"
STAND_IN_FOR = "fonts/default.gfn"
TIGHT_MARGIN = 1  # texels above and below the ink of a tight line
TIGHT_ALPHA = 64  # how opaque a texel must be to count as ink
FONT_COLORS_NAME = "pack/fontcolors.txt"
FONT_COLOR_PREFIX = "FontColor_color_"
_WHOLE_INT = re.compile(r"[+-]?\d+")
INK_CHARS = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"

# loadBitmapFont's stand-ins: (glyph, the character it stands in for).
# Only the Windows-1252 ones; the Cyrillic two are for Windows-1251.
STAND_INS = [
    (44, 0x201A),
    (44, 0x201E),
    (46, 0x2026),
    (43, 0x2020),
    (216, 0x2021),
    (94, 0x02C6),
    (37, 0x2030),
    (83, 0x0160),
    (60, 0x2039),
    (79, 0x0152),
    (90, 0x017D),
    (39, 0x2018),
    (39, 0x2019),
    (34, 0x201C),
    (34, 0x201D),
    (45, 0x2013),
    (45, 0x2014),
    (126, 0x02DC),
    (84, 0x2122),
    (115, 0x0161),
    (62, 0x203A),
    (111, 0x0153),
    (122, 0x017E),
    (89, 0x0178),
    (221, 0x00A6),
    (34, 0x00A8),
    (99, 0x00A9),
    (45, 0x00AD),
    (114, 0x00AE),
    (95, 0x00AF),
    (51, 0x00B3),
    (39, 0x00B4),
    (44, 0x00B8),
    (49, 0x00B9),
    (65, 0x00C0),
    (65, 0x00C1),
    (65, 0x00C2),
    (65, 0x00C3),
    (69, 0x00C8),
    (69, 0x00CA),
    (69, 0x00CB),
    (73, 0x00CC),
    (73, 0x00CD),
    (73, 0x00CE),
    (73, 0x00CF),
    (68, 0x00D0),
    (79, 0x00D2),
    (79, 0x00D3),
    (79, 0x00D4),
    (79, 0x00D5),
    (120, 0x00D7),
    (79, 0x00D8),
    (85, 0x00D9),
    (85, 0x00DA),
    (85, 0x00DB),
    (89, 0x00DD),
    (97, 0x00E3),
    (100, 0x00F0),
    (111, 0x00F5),
    (111, 0x00F8),
    (121, 0x00FD),
]


class FontError(ValueError):
    pass


@dataclass
class FntGlyph:
    left: float  # texture rectangle, in texels
    top: float
    right: float
    bottom: float
    width: float
    height: float
    kerning_left: float
    kerning_right: float
    ascent: float


@dataclass
class BitmapFont:
    size: float
    texture: str  # the .tex's name, without "fonts/" or ".tex"
    glyphs: list[FntGlyph]


def read_fnt(data: bytes) -> tuple[float, str, list[tuple[float, ...]]]:
    """The size, texture name and 256 raw glyphs of a .fnt (coordinates
    still 0 to 1)."""
    if len(data) < FNT_SIZE:
        raise FontError("file too small to be a valid font")
    size, one, two = struct.unpack_from("<fii", data, 0)
    if one != 1 or two != 1:
        raise FontError("unexpected value")
    name = data[12:FNT_HEADER].split(b"\0", 1)[0].decode("cp1252", errors="replace")
    glyphs = [FNT_GLYPH.unpack_from(data, FNT_HEADER + i * FNT_GLYPH.size) for i in range(GLYPHS)]
    return size, name, glyphs


def read_tex(data: bytes) -> tuple[int, int, bytes]:
    """Width, height and RGBA rows (top first) of a .tex. A short file is
    padded with zeros: OpenMW warns and uses what there is."""
    if len(data) < 8:
        raise FontError("file too small to be a valid bitmap")
    width, height = struct.unpack_from("<ii", data, 0)
    if width <= 0 or height <= 0:
        raise FontError("width and height must be positive")
    if width > 8192 or height > 8192:
        raise FontError(f"bitmap too large ({width} x {height})")
    pixels = data[8 : 8 + width * height * 4]
    return width, height, pixels + bytes(width * height * 4 - len(pixels))


def load_font(fnt: bytes, tex_width: int, tex_height: int) -> BitmapFont:
    size, name, raw = read_fnt(fnt)
    glyphs = []
    for g in raw:
        _, tlx, tly, trx, _try, _blx, bly, _brx, _bry, w, h, kl, kr, ascent = g
        left, top = tlx * tex_width, tly * tex_height
        glyphs.append(FntGlyph(left, top, trx * tex_width, bly * tex_height, w, h, kl, kr, ascent))
    return BitmapFont(size, name, glyphs)


def glyph_for_byte() -> list[int]:
    """Which glyph each byte of Windows-1252 text shows: its own, unless a
    stand-in for its character comes earlier (see the module's notes)."""
    best = list(range(GLYPHS))
    for byte in range(GLYPHS):
        try:
            char = ord(bytes([byte]).decode("cp1252"))
        except UnicodeDecodeError:
            continue  # unused in Windows-1252: no stand-in names it
        for glyph, stands_for in STAND_INS:
            if stands_for == char and glyph < best[byte]:
                best[byte] = glyph
    return best


def _texel_rect(g: FntGlyph, tex_width: int, tex_height: int) -> tuple[int, int, int, int]:
    """The glyph's texture rectangle in whole texels, inside the texture:
    x, y, width, height (0 by 0 when it has none)."""
    x0 = min(max(round(g.left), 0), tex_width)
    y0 = min(max(round(g.top), 0), tex_height)
    x1 = min(max(round(g.right), x0), tex_width)
    y1 = min(max(round(g.bottom), y0), tex_height)
    return x0, y0, x1 - x0, y1 - y0


def _pack_rows(sizes: list[tuple[int, int]], width: int) -> list[tuple[int, int]] | None:
    """Places rectangles in rows, tallest first, a texel apart and a texel
    from the edges; None if one doesn't fit across. Returns positions in
    the order given, plus the height used as the last entry."""
    order = sorted(range(len(sizes)), key=lambda i: (-sizes[i][1], -sizes[i][0], i))
    places: list[tuple[int, int]] = [(0, 0)] * len(sizes)
    x = y = 1
    row = 0
    for i in order:
        w, h = sizes[i]
        if w + 2 > width:
            return None
        if x + w + 1 > width:
            x, y, row = 1, y + row + 1, 0
        places[i] = (x, y)
        x += w + 1
        row = max(row, h)
    return places + [(0, y + row + 1)]


def _round_up(value: int, step: int) -> int:
    return (value + step - 1) // step * step


def _ia4_tiles(texels: bytearray, width: int, height: int) -> bytes:
    """Row-by-row IA4 bytes into GX's tiles: 8 x 4 texels, 32 bytes each,
    left to right, then down."""
    out = bytearray(width * height)
    i = 0
    for ty in range(0, height, 4):
        for tx in range(0, width, 8):
            for y in range(ty, ty + 4):
                row = y * width + tx
                out[i : i + 8] = texels[row : row + 8]
                i += 8
    return bytes(out)


def ia4(r: int, g: int, b: int, a: int) -> int:
    """One RGBA texel as IA4: alpha in the top four bits, intensity (the
    luminance, BT.601) in the bottom four."""
    luma = (299 * r + 587 * g + 114 * b + 500) // 1000
    return ((a * 15 + 127) // 255) << 4 | (luma * 15 + 127) // 255


def ink_rows(font: BitmapFont, pixels: bytes, tex_width: int, tex_height: int) -> tuple[int, int]:
    """The top and bottom of the ink of the letters and digits, in the
    line's pixels (0 is the line's top): from the top of the tallest to
    the bottom of the lowest."""
    top, bottom = math.inf, -math.inf
    for c in INK_CHARS:
        g = font.glyphs[c]
        x, y, w, h = _texel_rect(g, tex_width, tex_height)
        rows = [
            r
            for r in range(h)
            if any(pixels[((y + r) * tex_width + x + i) * 4 + 3] >= TIGHT_ALPHA for i in range(w))
        ]
        if not rows:
            continue
        # The texture's rows are drawn int(height) tall from the bearing.
        scale = int(g.height) / h if h else 1.0
        bearing = font.size - g.ascent
        top = min(top, bearing + rows[0] * scale)
        bottom = max(bottom, bearing + (rows[-1] + 1) * scale)
    if top == math.inf:
        raise FontError("no letters or digits to measure")
    return math.floor(top), math.ceil(bottom)


def build_gfn(
    fnt: bytes, tex: bytes, tight: bool = False, stand_ins: bool = True
) -> tuple[bytes, dict]:
    """A .gfn from a .fnt and its .tex, and what went into it (for the
    build's summary). tight: a menu font, its line cut to its letters (see
    the module's notes). stand_ins: loadBitmapFont's, for a game font;
    without them, byte i shows glyph i (a font baked from TrueType)."""
    tex_width, tex_height, pixels = read_tex(tex)
    font = load_font(fnt, tex_width, tex_height)
    line_size, shift = font.size, 0.0
    if tight:
        top, bottom = ink_rows(font, pixels, tex_width, tex_height)
        line_size = float(bottom - top + 2 * TIGHT_MARGIN)
        shift = float(top - TIGHT_MARGIN)

    # One atlas rectangle per distinct texture rectangle.
    rects: dict[tuple[int, int, int, int], int] = {}
    glyph_rect: list[int] = []
    for g in font.glyphs:
        r = _texel_rect(g, tex_width, tex_height)
        if r[2] == 0 or r[3] == 0:
            glyph_rect.append(-1)
            continue
        glyph_rect.append(rects.setdefault(r, len(rects)))
    sources = list(rects)
    sizes = [(r[2], r[3]) for r in sources]

    best = None
    for width in (64, 128, 256, 512, 1024):
        packed = _pack_rows(sizes, width)
        if packed is None:
            continue
        height = _round_up(max(packed[-1][1], 4), 4)
        if height > MAX_ATLAS:
            continue
        if best is None or width * height < best[0] * best[1]:
            best = (width, height, packed[:-1])
    if best is None:
        raise FontError("the glyphs don't fit in a 1024 x 1024 texture")
    atlas_width, atlas_height, places = best

    texels = bytearray(atlas_width * atlas_height)
    for (sx, sy, w, h), (dx, dy) in zip(sources, places):
        for y in range(h):
            src = ((sy + y) * tex_width + sx) * 4
            dst = (dy + y) * atlas_width + dx
            for x in range(w):
                p = src + x * 4
                texels[dst + x] = ia4(pixels[p], pixels[p + 1], pixels[p + 2], pixels[p + 3])
    texel_data = _ia4_tiles(texels, atlas_width, atlas_height)

    table = bytearray()
    for glyph in glyph_for_byte() if stand_ins else range(GLYPHS):
        g = font.glyphs[glyph]
        index = glyph_rect[glyph]
        if index < 0:
            ax = ay = aw = ah = 0
        else:
            (ax, ay), (aw, ah) = places[index], sizes[index]
        table += struct.pack(
            ">4H5f4x",
            ax,
            ay,
            aw,
            ah,
            float(int(g.width)),  # MyGUI's IntSize
            float(int(g.height)),
            g.width + g.kerning_right,
            g.kerning_left,
            font.size - g.ascent - shift,
        )

    texel_offset = HEADER_SIZE + GLYPHS * GLYPH_SIZE
    header = struct.pack(
        ">4sHBxfHHIIB7x",
        MAGIC,
        VERSION,
        GX_TF_IA4,
        line_size,
        atlas_width,
        atlas_height,
        texel_offset,
        len(texel_data),
        CURSOR,
    )
    assert len(header) == HEADER_SIZE and len(table) == GLYPHS * GLYPH_SIZE
    info = {
        "size": line_size,
        "texture": font.texture,
        "atlas": (atlas_width, atlas_height),
        "glyphs": len(sources),
        "source": (tex_width, tex_height),
    }
    return header + bytes(table) + texel_data, info


def game_fonts(vfs, fallback: dict) -> tuple[list[tuple[str, bytes, dict]], list[str]]:
    """The fonts for the pack: (pack name, .gfn, info) for each the data
    has, and a note for each it doesn't. As in OpenMW, the game's font
    (Fonts:Font 0) that can't be read is MysticCards (info "stand_in");
    the scroll font isn't drawn yet, so it gets no stand-in (OpenMW's is
    DemonicLetters)."""
    fonts, notes = [], []
    for pack_name, key in FONTS.items():
        found = _game_font(vfs, fallback, pack_name, key, notes)
        if found is not None:
            fonts.append(found)
        elif pack_name == STAND_IN_FOR and STAND_IN_FONT.is_file():
            gfn = STAND_IN_FONT.read_bytes()
            size = struct.unpack_from(">f", gfn, 8)[0]
            fonts.append((pack_name, gfn, {"name": "MysticCards", "size": size, "stand_in": True}))
            notes[-1] += "; OpenMW's MysticCards instead"
        else:
            notes[-1] += "; the Wii uses its debug font there"
    return fonts, notes


def _game_font(vfs, fallback: dict, pack_name: str, key: str, notes: list[str]):
    """One of the game's fonts as (pack name, .gfn, info), or None with a
    note saying why."""
    name = str(fallback.get(key, ""))
    fnt_path = f"fonts\\{name.lower()}.fnt"
    if not name or fnt_path not in vfs:
        notes.append(f"{pack_name}: no fonts\\{name}.fnt ({key})")
        return None
    try:
        fnt = vfs.read(fnt_path)
        _size, texture, _glyphs = read_fnt(fnt)
        tex_path = f"fonts\\{texture.lower()}.tex"
        if tex_path not in vfs:
            notes.append(f"{pack_name}: {name}.fnt's texture fonts\\{texture}.tex is missing")
            return None
        gfn, info = build_gfn(fnt, vfs.read(tex_path))
    except FontError as e:
        notes.append(f"{pack_name}: {name}.fnt: {e}")
        return None
    info["name"] = name
    return pack_name, gfn, info


def menu_fonts(vfs) -> tuple[list[tuple[str, bytes, dict]], list[str]]:
    """The fonts the Options menu offers for the menus' text: the game's
    (built tight from the player's data) and the free ones baked into the
    repository. (pack name, .gfn, info) each, and a note for each missing."""
    fonts, notes = [], []
    for pack_name, name in MENU_FONTS.items():
        fnt_path = f"fonts\\{name}.fnt"
        if fnt_path not in vfs:
            notes.append(f"{pack_name}: no fonts\\{name}.fnt")
            continue
        try:
            fnt = vfs.read(fnt_path)
            _size, texture, _glyphs = read_fnt(fnt)
            tex_path = f"fonts\\{texture.lower()}.tex"
            if tex_path not in vfs:
                notes.append(f"{pack_name}: {name}.fnt's texture fonts\\{texture}.tex is missing")
                continue
            gfn, info = build_gfn(fnt, vfs.read(tex_path), tight=True)
        except FontError as e:
            notes.append(f"{pack_name}: {name}.fnt: {e}")
            continue
        info["name"] = name
        fonts.append((pack_name, gfn, info))
    for path in sorted(MENU_FONT_DIR.glob("*.gfn")):
        data = path.read_bytes()
        size = struct.unpack_from(">f", data, 8)[0]
        fonts.append((f"fonts/menu/{path.name}", data, {"name": path.stem, "size": size}))
    return fonts, notes


def _mygui_int(text: str) -> int:
    """MyGUI::utility::parseInt: the whole text as a whole number (blanks
    around it allowed), else 0 ("96x" is 0, not 96)."""
    text = text.strip(" \t\n\r\v\f")
    return int(text) if _WHOLE_INT.fullmatch(text) else 0


def font_color(value: str) -> tuple[int, int, int]:
    """A [FontColor] value as OpenMW reads it (components/widgets/tags.cpp,
    replaceTag): spaces dropped, split at commas, each part read whole by
    MyGUI's parseInt, a missing part 0. Parts after the third are ignored
    (OpenMW would write past its array). Kept to 0..255, as the screen
    keeps a color's channels to 0..1."""
    parts = ["", "", ""]
    j = 0
    for ch in str(value):
        if ch == ",":
            j += 1
        elif ch != " " and j < 3:
            parts[j] += ch
    return tuple(min(255, max(0, _mygui_int(p))) for p in parts)


def font_colors(fallback: dict) -> bytes:
    """pack/fontcolors.txt: each Morrowind.ini [FontColor] color, a line
    "name<tab>r g b" ("normal\t202 165 96"), names without "color_"."""
    lines = []
    for key in sorted(fallback):
        if key.startswith(FONT_COLOR_PREFIX):
            r, g, b = font_color(fallback[key])
            lines.append(f"{key[len(FONT_COLOR_PREFIX) :]}\t{r} {g} {b}")
    return ("\n".join(lines) + "\n").encode("ascii")

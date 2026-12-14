"""Tests for font.py: the game's bitmap fonts (.fnt and .tex) into .gfn."""

import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import font  # noqa: E402
from vfs import Vfs  # noqa: E402


def make_fnt(size: float, texture: str, glyphs: dict, tex_size: tuple[int, int]) -> bytes:
    """A .fnt. glyphs: byte -> (x, y, w, h, kerning left, kerning right,
    ascent), the rectangle in texels of a texture tex_size big; the drawn
    size is the rectangle's. Other glyphs are empty."""
    tw, th = tex_size
    out = struct.pack("<fii", size, 1, 1) + texture.encode().ljust(284, b"\0")
    for i in range(256):
        x, y, w, h, kl, kr, ascent = glyphs.get(i, (0, 0, 0, 0, 0.0, 0.0, 0.0))
        left, top, right, bottom = x / tw, y / th, (x + w) / tw, (y + h) / th
        out += struct.pack(
            "<f8f5f", 0.0, left, top, right, top, left, bottom, right, bottom, w, h, kl, kr, ascent
        )
    return out


def make_tex(width: int, height: int, rgba: bytes) -> bytes:
    return struct.pack("<ii", width, height) + rgba


def solid_tex(width: int, height: int, rects: dict) -> bytes:
    """A texture, transparent but for rectangles (x, y, w, h) -> RGBA."""
    pixels = bytearray(width * height * 4)
    for (x, y, w, h), color in rects.items():
        for yy in range(y, y + h):
            for xx in range(x, x + w):
                pixels[(yy * width + xx) * 4 : (yy * width + xx) * 4 + 4] = bytes(color)
    return make_tex(width, height, bytes(pixels))


def parse_gfn(data: bytes):
    magic, version, fmt, size, aw, ah, offset, length, cursor = struct.unpack_from(
        ">4sHBxfHHIIB", data, 0
    )
    glyphs = [struct.unpack_from(">4H5f", data, 32 + i * 32) for i in range(256)]
    return {
        "magic": magic,
        "version": version,
        "format": fmt,
        "size": size,
        "atlas": (aw, ah),
        "offset": offset,
        "length": length,
        "cursor": cursor,
        "glyphs": glyphs,
        "texels": data[offset : offset + length],
    }


def texel(gfn: dict, x: int, y: int) -> int:
    """The IA4 byte at (x, y) of the atlas, undoing GX's 8 x 4 tiles."""
    aw = gfn["atlas"][0]
    i = ((y // 4) * (aw // 8) + x // 8) * 32 + (y % 4) * 8 + x % 8
    return gfn["texels"][i]


class FontTest(unittest.TestCase):
    def setUp(self):
        # A: 6 x 10 at (0, 0), white; B: 4 x 10 at (8, 0), grey; ': 2 x 3.
        self.glyphs = {
            ord("A"): (0, 0, 6, 10, 1.0, 1.0, 12.0),
            ord("B"): (8, 0, 4, 10, 0.0, 2.0, 12.0),
            ord("'"): (16, 0, 2, 3, 1.0, 1.0, 12.0),
            0x91: (20, 0, 2, 3, 0.0, 0.0, 12.0),  # its own glyph for ‘
            0x87: (24, 0, 3, 3, 0.0, 0.0, 12.0),  # ‡'s own glyph
            216: (28, 0, 3, 3, 0.0, 0.0, 12.0),  # ╫, its later stand-in
        }
        self.tex = solid_tex(
            32,
            16,
            {
                (0, 0, 6, 10): (255, 255, 255, 255),
                (8, 0, 4, 10): (128, 128, 128, 255),
                (16, 0, 2, 3): (255, 255, 255, 128),
            },
        )
        self.fnt = make_fnt(16.0, "test_font", self.glyphs, (32, 16))

    def test_header(self):
        data, info = font.build_gfn(self.fnt, self.tex)
        gfn = parse_gfn(data)
        self.assertEqual(gfn["magic"], b"GFNT")
        self.assertEqual(gfn["version"], 1)
        self.assertEqual(gfn["format"], font.GX_TF_IA4)
        self.assertEqual(gfn["size"], 16.0)
        self.assertEqual(gfn["offset"], 32 + 256 * 32)
        self.assertEqual(gfn["offset"] % 32, 0)
        aw, ah = gfn["atlas"]
        self.assertEqual(gfn["length"], aw * ah)
        self.assertEqual((aw % 8, ah % 4), (0, 0))
        self.assertEqual(len(data), gfn["offset"] + gfn["length"])
        self.assertEqual(gfn["cursor"], ord("|"))
        self.assertEqual(info["glyphs"], 6)
        self.assertEqual(info["texture"], "test_font")

    def test_metrics_follow_mygui(self):
        gfn = parse_gfn(font.build_gfn(self.fnt, self.tex)[0])
        _x, _y, w, h, width, height, advance, bearing_x, bearing_y = gfn["glyphs"][ord("A")]
        self.assertEqual((w, h), (6, 10))
        self.assertEqual((width, height), (6.0, 10.0))
        self.assertEqual(advance, 7.0)  # width + kerning right
        self.assertEqual(bearing_x, 1.0)  # kerning left
        self.assertEqual(bearing_y, 4.0)  # size - ascent

    def test_texels(self):
        gfn = parse_gfn(font.build_gfn(self.fnt, self.tex)[0])
        ax, ay, w, h = gfn["glyphs"][ord("A")][:4]
        self.assertEqual(texel(gfn, ax, ay), 0xFF)
        self.assertEqual(texel(gfn, ax + w - 1, ay + h - 1), 0xFF)
        # a texel apart: the one before and after are empty
        self.assertEqual(texel(gfn, ax - 1, ay), 0)
        self.assertEqual(texel(gfn, ax + w, ay), 0)
        bx, by = gfn["glyphs"][ord("B")][:2]
        self.assertEqual(texel(gfn, bx, by), 0xF0 | font.ia4(128, 128, 128, 255) & 0xF)
        qx, qy = gfn["glyphs"][ord("'")][:2]
        self.assertEqual(texel(gfn, qx, qy) >> 4, 8)  # alpha 128 -> 8 of 15

    def test_ia4(self):
        self.assertEqual(font.ia4(255, 255, 255, 255), 0xFF)
        self.assertEqual(font.ia4(0, 0, 0, 0), 0x00)
        self.assertEqual(font.ia4(0, 0, 0, 255), 0xF0)

    def test_stand_ins_only_when_earlier(self):
        table = font.glyph_for_byte()
        self.assertEqual(table[0x91], 39)  # ‘ -> ', an earlier glyph
        self.assertEqual(table[0xC0], 65)  # À -> A
        self.assertEqual(table[0x87], 0x87)  # ‡ keeps its own: ╫ (216) comes later
        self.assertEqual(table[0xA6], 0xA6)  # ¦ likewise (▌ is 221)
        self.assertEqual(table[0x95], 0x95)  # "omitted" •: MyGUI already has it
        self.assertEqual(table[ord("A")], ord("A"))
        gfn = parse_gfn(font.build_gfn(self.fnt, self.tex)[0])
        self.assertEqual(gfn["glyphs"][0x91], gfn["glyphs"][ord("'")])
        self.assertEqual(gfn["glyphs"][0x87][2:4], (3, 3))

    def test_empty_glyphs(self):
        gfn = parse_gfn(font.build_gfn(self.fnt, self.tex)[0])
        self.assertEqual(gfn["glyphs"][ord("z")][:4], (0, 0, 0, 0))

    def test_shared_rectangles_packed_once(self):
        glyphs = dict(self.glyphs)
        glyphs[ord("C")] = glyphs[ord("A")]
        _data, info = font.build_gfn(make_fnt(16.0, "t", glyphs, (32, 16)), self.tex)
        self.assertEqual(info["glyphs"], 6)

    def test_rectangles_clamped_to_texture(self):
        glyphs = {ord("A"): (28, 12, 10, 10, 0.0, 0.0, 12.0)}
        gfn = parse_gfn(font.build_gfn(make_fnt(16.0, "t", glyphs, (32, 16)), self.tex)[0])
        self.assertEqual(gfn["glyphs"][ord("A")][2:4], (4, 4))

    def test_bad_files(self):
        with self.assertRaises(font.FontError):
            font.read_fnt(b"\0" * 10)
        bad = struct.pack("<fii", 16.0, 2, 1) + self.fnt[12:]
        with self.assertRaises(font.FontError):
            font.read_fnt(bad)
        with self.assertRaises(font.FontError):
            font.read_tex(struct.pack("<ii", 0, 4))
        # a short texture is padded, as OpenMW reads what there is
        w, h, pixels = font.read_tex(struct.pack("<ii", 2, 2) + b"\xff" * 4)
        self.assertEqual(len(pixels), 16)

    def test_game_fonts(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            fonts = Path(tmp) / "Fonts"
            fonts.mkdir()
            (fonts / "Magic_Cards_Regular.fnt").write_bytes(
                make_fnt(16.0, "Magic_Cards_Regular", self.glyphs, (32, 16))
            )
            (fonts / "magic_cards_regular.tex").write_bytes(self.tex)
            vfs = Vfs()
            vfs.add_dir(tmp)
            found, notes = font.game_fonts(
                vfs, {"Fonts_Font_0": "magic_cards_regular", "Fonts_Font_2": "daedric_font"}
            )
        self.assertEqual([f[0] for f in found], ["fonts/default.gfn"])
        self.assertEqual(found[0][2]["name"], "magic_cards_regular")
        self.assertEqual(len(notes), 1)
        self.assertIn("daedric_font", notes[0])
        self.assertIn("debug font", notes[0])

    def test_missing_game_font_is_mystic_cards(self):
        # OpenMW's FontLoader::loadFonts: no Fonts:Font 0, so MysticCards.
        found, notes = font.game_fonts(Vfs(), {"Fonts_Font_0": "magic_cards_regular"})
        self.assertEqual([f[0] for f in found], ["fonts/default.gfn"])
        gfn, info = found[0][1], found[0][2]
        self.assertTrue(info["stand_in"])
        self.assertEqual(gfn, font.STAND_IN_FONT.read_bytes())
        self.assertEqual(parse_gfn(gfn)["size"], 16.0)  # 16 pt at 70 dpi: 16 ppem, line 16
        self.assertIn("MysticCards", notes[0])

    def test_mystic_cards_glyphs(self):
        gfn = parse_gfn(font.STAND_IN_FONT.read_bytes())
        glyphs = gfn["glyphs"]
        # every printable byte draws something or moves on; "€" isn't in its
        # codes, so it shows the substitute, "_"
        self.assertGreater(glyphs[ord("A")][6], 0)
        self.assertGreater(glyphs[ord(" ")][6], 0)
        self.assertEqual(glyphs[0x80], glyphs[ord("_")])
        self.assertNotEqual(glyphs[0x93], glyphs[ord('"')])  # its own curly quote

    def test_tight_line_is_the_letters_ink(self):
        # A and B are drawn from 4 (16 - ascent 12) to 14: a line of 10 plus
        # a texel above and below, everything moved up by 3.
        data, info = font.build_gfn(self.fnt, self.tex, tight=True)
        gfn = parse_gfn(data)
        self.assertEqual(gfn["size"], 12.0)
        self.assertEqual(info["size"], 12.0)
        self.assertEqual(gfn["glyphs"][ord("A")][8], 1.0)
        self.assertEqual(gfn["glyphs"][ord("'")][8], 1.0)  # moved with the letters
        # the rest of a glyph is as it was
        loose = parse_gfn(font.build_gfn(self.fnt, self.tex)[0])
        self.assertEqual(gfn["glyphs"][ord("A")][:8], loose["glyphs"][ord("A")][:8])

    def test_tight_ignores_faint_texels(self):
        tex = solid_tex(
            32,
            16,
            {
                (0, 0, 6, 10): (255, 255, 255, 255),
                (0, 0, 6, 2): (255, 255, 255, font.TIGHT_ALPHA - 1),
                (8, 0, 4, 10): (128, 128, 128, 255),
                (8, 0, 4, 2): (128, 128, 128, font.TIGHT_ALPHA - 1),
            },
        )
        # the ink is 6 to 14: the faint rows don't count
        gfn = parse_gfn(font.build_gfn(self.fnt, tex, tight=True)[0])
        self.assertEqual(gfn["size"], 10.0)
        self.assertEqual(gfn["glyphs"][ord("A")][8], -1.0)

    def test_tight_needs_letters(self):
        fnt = make_fnt(16.0, "t", {ord("'"): (16, 0, 2, 3, 1.0, 1.0, 12.0)}, (32, 16))
        with self.assertRaises(font.FontError):
            font.build_gfn(fnt, self.tex, tight=True)

    def test_menu_fonts(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            fonts = Path(tmp) / "Fonts"
            fonts.mkdir()
            (fonts / "Magic_Cards_Regular.fnt").write_bytes(
                make_fnt(16.0, "Magic_Cards_Regular", self.glyphs, (32, 16))
            )
            (fonts / "magic_cards_regular.tex").write_bytes(self.tex)
            vfs = Vfs()
            vfs.add_dir(tmp)
            found, notes = font.menu_fonts(vfs)
        names = [f[0] for f in found]
        self.assertEqual(names[0], "fonts/menu/magiccards.gfn")
        self.assertEqual(parse_gfn(found[0][1])["size"], 12.0)  # tight
        self.assertEqual(len(notes), 2)  # no Century Gothic
        # the free fonts baked into the repository, as they are
        baked = sorted(p.name for p in font.MENU_FONT_DIR.glob("*.gfn"))
        self.assertEqual(names[1:], [f"fonts/menu/{n}" for n in baked])
        self.assertEqual(baked, ["alegreya.gfn", "fira.gfn", "montserrat.gfn"])
        for _name, data, info in found[1:]:
            gfn = parse_gfn(data)
            self.assertEqual(gfn["magic"], b"GFNT")
            self.assertEqual(info["size"], gfn["size"])
            self.assertEqual(len(data), gfn["offset"] + gfn["length"])


class FontColorTest(unittest.TestCase):
    """[FontColor] values read as OpenMW's replaceTag reads them."""

    def test_plain(self):
        self.assertEqual(font.font_color("202,165,96"), (202, 165, 96))

    def test_spaces_dropped(self):
        self.assertEqual(font.font_color(" 250, 240 ,2 30"), (250, 240, 230))

    def test_part_not_a_whole_number_is_zero(self):
        # MyGUI reads each part whole: trailing letters or a decimal give 0.
        self.assertEqual(font.font_color("96x,1.5,7"), (0, 0, 7))

    def test_missing_parts_are_zero(self):
        self.assertEqual(font.font_color("12"), (12, 0, 0))
        self.assertEqual(font.font_color("1,2,3,4"), (1, 2, 3))

    def test_kept_to_a_byte(self):
        self.assertEqual(font.font_color("300,-5,+40"), (255, 0, 40))

    def test_file(self):
        from ini_keys import DEFAULTS

        text = font.font_colors(dict(DEFAULTS, FontColor_color_normal="1, 2,3")).decode()
        lines = dict(line.split("\t") for line in text.splitlines())
        self.assertEqual(lines["normal"], "1 2 3")
        self.assertEqual(lines["header"], "223 201 159")
        self.assertNotIn("Fonts_Font_0", text)


if __name__ == "__main__":
    unittest.main()

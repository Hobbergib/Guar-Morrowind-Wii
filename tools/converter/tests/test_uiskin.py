"""Tests for uiskin.py: the game's window textures (textures\\menu_*.dds) into .gtx."""

import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import uiskin  # noqa: E402
from test_texture import dds  # noqa: E402
from texture import GX_TF_RGB5A3, decode_gx_level, read_gtx  # noqa: E402


def piece(width, height, rgba=(10, 20, 30, 255)):
    pixel = struct.pack("<4B", rgba[2], rgba[1], rgba[0], rgba[3])  # BGRA, as the masks say
    return dds(width, height, levels=[pixel * (width * height)])


class UiSkinTest(unittest.TestCase):
    def test_pieces_are_the_skins(self):
        names = uiskin.piece_names()
        self.assertEqual(len(names), 34)  # the engine's PIECE_COUNT (ui/uiskin.c)
        self.assertEqual(names[0], "thick_border_top")
        self.assertIn("thin_border_bottom_right_corner", names)
        self.assertEqual(names[-1], "divider")
        self.assertEqual(uiskin.source_name("divider"), "textures\\menu_divider.dds")
        self.assertEqual(uiskin.pack_name("divider"), "ui/divider.gtx")

    def test_convert_keeps_size_and_colour(self):
        tex = read_gtx(uiskin.convert(piece(512, 4), "x"))
        self.assertEqual(
            (tex.width, tex.height, tex.gx_format, tex.levels), (512, 4, GX_TF_RGB5A3, 1)
        )
        _w, _h, rgba = decode_gx_level(tex, 0)
        r, g, b, a = rgba[0:4]
        self.assertEqual(a, 255)
        self.assertLessEqual(abs(r - 10) + abs(g - 20) + abs(b - 30), 24)

    def test_tiny_corner(self):
        tex = read_gtx(uiskin.convert(piece(2, 2), "x"))
        self.assertEqual((tex.width, tex.height), (2, 2))

    def test_build_reports_missing(self):
        files = {uiskin.source_name(p): piece(4, 4) for p in uiskin.piece_names()[:-1]}
        out, missing = uiskin.build(set(files), files.__getitem__)
        self.assertEqual(len(out), 33)
        self.assertEqual(missing, ["textures\\menu_divider.dds"])


if __name__ == "__main__":
    unittest.main()

"""Tests for splash.py: the loading screen's pictures (splash/*.tga) into .gtx."""

import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import splash  # noqa: E402
from bsa import write_bsa  # noqa: E402
from test_texture import dds  # noqa: E402
from texture import GX_TF_RGB565, decode_gx_level, read_gtx  # noqa: E402
from vfs import Vfs  # noqa: E402


def tga(width, height, pixels, bits=24, rle=False, top_first=False, grey=False):
    """A TGA of RGB(A) tuples (or grey bytes), given rows top first."""
    rows = [pixels[y * width : (y + 1) * width] for y in range(height)]
    if not top_first:
        rows.reverse()
    step = bits // 8

    def pixel(p):
        if grey:
            return bytes([p])
        b = bytes([p[2], p[1], p[0]])
        return b + bytes([p[3] if len(p) > 3 else 255]) if step == 4 else b

    flat = [pixel(p) for row in rows for p in row]
    if rle:  # one run of the first pixel, the rest raw, one a packet
        body = bytes([0x80 | 1]) + flat[0]  # two of the first pixel...
        rest = flat[2:]
        assert flat[1] == flat[0], "the test's first two pixels must match"
        for p in rest:
            body += bytes([0]) + p
    else:
        body = b"".join(flat)
    kind = (11 if rle else 3) if grey else (10 if rle else 2)
    desc = 0x20 if top_first else 0
    header = struct.pack("<BBBHHBHHHHBB", 3, 0, kind, 0, 0, 0, 0, 0, width, height, bits, desc)
    return header + b"abc" + body  # an image ID of 3 bytes, skipped


class FindTest(unittest.TestCase):
    def test_names_under_splash_with_image_extensions(self):
        names = [
            "splash\\splash_netch.tga",
            "splash\\more\\deep.dds",  # any depth, as OpenMW's recursive iterator
            "splash\\notes.txt",
            "splash\\pic.jpg",  # OpenMW's, though the converter can't read it
            "textures\\splash\\x.tga",
            "splashes.tga",
        ]
        self.assertEqual(
            splash.find(names),
            ["splash\\more\\deep.dds", "splash\\pic.jpg", "splash\\splash_netch.tga"],
        )

    def test_finds_them_in_folders_and_archives(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = Path(tmp)
            (data / "Splash").mkdir()
            (data / "Splash" / "Splash_Loose.TGA").write_bytes(b"x")
            write_bsa(data / "Extra.bsa", {"splash\\splash_packed.tga": b"y"})
            vfs = Vfs()
            vfs.add_archive(data / "Extra.bsa")
            vfs.add_dir(data)
            self.assertEqual(
                splash.find(vfs.names()),
                ["splash\\splash_loose.tga", "splash\\splash_packed.tga"],
            )

    def test_pack_name(self):
        self.assertEqual(splash.pack_name("splash\\splash_netch.tga"), "splash/splash_netch.gtx")
        self.assertEqual(splash.pack_name("splash\\a.b\\c.dds"), "splash/a.b/c.gtx")

    def test_pack_names_keep_the_extension_when_stems_match(self):
        names = ["splash\\splash_netch.dds", "splash\\splash_netch.tga", "splash\\splash_guar.tga"]
        self.assertEqual(
            splash.pack_names(names),
            [
                "splash/splash_netch.dds.gtx",
                "splash/splash_netch.tga.gtx",
                "splash/splash_guar.gtx",
            ],
        )


class TgaTest(unittest.TestCase):
    RED, GREEN, BLUE, WHITE = (255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 255)

    def check(self, data, expect):
        width, height, rgba = splash.read_tga(data)
        self.assertEqual((width, height), (2, 2))
        got = [tuple(rgba[i : i + 4]) for i in range(0, len(rgba), 4)]
        self.assertEqual(got, [p + (255,) if len(p) == 3 else p for p in expect])

    def test_bottom_first_rows_come_out_top_first(self):
        px = [self.RED, self.GREEN, self.BLUE, self.WHITE]
        self.check(tga(2, 2, px), px)

    def test_top_first(self):
        px = [self.RED, self.GREEN, self.BLUE, self.WHITE]
        self.check(tga(2, 2, px, top_first=True), px)

    def test_32_bits(self):
        px = [(1, 2, 3, 4), (5, 6, 7, 8), (9, 10, 11, 12), (13, 14, 15, 16)]
        self.check(tga(2, 2, px, bits=32), px)

    def test_rle(self):
        # The file holds the bottom row first: RED RED (one run), BLUE, WHITE.
        px = [self.BLUE, self.WHITE, self.RED, self.RED]
        self.check(tga(2, 2, px, rle=True), px)

    def test_grey(self):
        width, height, rgba = splash.read_tga(tga(2, 1, [10, 200], bits=8, grey=True))
        self.assertEqual(rgba, bytes([10, 10, 10, 255, 200, 200, 200, 255]))

    def test_refuses_what_it_cant_read(self):
        colour_mapped = struct.pack("<BBBHHBHHHHBB", 0, 1, 1, 0, 2, 24, 0, 0, 1, 1, 8, 0)
        with self.assertRaises(splash.SplashError):
            splash.read_tga(colour_mapped + b"\0" * 10)
        with self.assertRaises(splash.SplashError):
            splash.read_tga(b"short")
        with self.assertRaises(splash.SplashError):  # pixels missing
            splash.read_tga(tga(2, 2, [self.RED] * 4)[:-3])
        with self.assertRaises(splash.SplashError):
            splash.read_picture("splash\\x.png", b"\x89PNG")


class ResizeTest(unittest.TestCase):
    def test_weights_cover_each_texel_once(self):
        for src, dst in ((1024, 640), (1024, 480), (3, 7), (640, 640)):
            weights = splash._area_weights(src, dst)
            self.assertEqual(len(weights), dst)
            for taps in weights:
                self.assertAlmostEqual(sum(w for _j, w in taps), 1.0)
            per_source = [0.0] * src
            for taps in weights:
                for j, w in taps:
                    per_source[j] += w
            for total in per_source:  # every source texel counts as much
                self.assertAlmostEqual(total, dst / src)

    def test_averages_the_area(self):
        # 4 x 1: black, white, black, white -> 2 x 1: two greys
        rgba = bytes([0, 0, 0, 255, 255, 255, 255, 255] * 2)
        self.assertEqual(splash.resize(4, 1, rgba, 2, 1), bytes([128] * 6))
        # 2 x 2 -> 1 x 1: the mean of the four
        rgba = bytes([255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 0, 0, 0, 255])
        self.assertEqual(splash.resize(2, 2, rgba, 1, 1), bytes([64, 64, 64]))

    def test_alpha_is_dropped(self):
        rgba = bytes([10, 20, 30, 0])
        self.assertEqual(splash.resize(1, 1, rgba, 2, 2), bytes([10, 20, 30] * 4))


class ConvertTest(unittest.TestCase):
    def test_rgb565_tiles(self):
        # 8 x 4: two 4x4 tiles side by side; the left one red, the right blue
        rgb = b"".join(
            bytes([255, 0, 0]) if x < 4 else bytes([0, 0, 255]) for _y in range(4) for x in range(8)
        )
        tiles = splash.rgb565_tiles(rgb, 8, 4)
        self.assertEqual(len(tiles), 64)
        self.assertEqual(tiles[:32], struct.pack(">H", 0xF800) * 16)
        self.assertEqual(tiles[32:], struct.pack(">H", 0x001F) * 16)

    def quadrants(self, gtx):
        tex = read_gtx(gtx)
        self.assertEqual((tex.width, tex.height, tex.gx_format, tex.levels), (640, 480, 0x4, 1))
        self.assertEqual(tex.gx_format, GX_TF_RGB565)
        self.assertEqual(len(tex.data), 640 * 480 * 2)
        width, _height, rgba = decode_gx_level(tex, 0)

        def at(x, y):
            o = (y * width + x) * 4
            return tuple(rgba[o : o + 3])

        return at(100, 100), at(540, 100), at(100, 380), at(540, 380)

    def test_tga_keeps_its_corners(self):
        # 64 x 64, a colour in each quarter, squeezed to 4:3 as OpenMW shows it
        red, green, blue, white = (255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 255)
        px = [
            (red if x < 32 else green) if y < 32 else (blue if x < 32 else white)
            for y in range(64)
            for x in range(64)
        ]
        corners = self.quadrants(splash.convert("splash\\t.tga", tga(64, 64, px)))
        self.assertEqual(corners, ((255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 255)))

    def test_dds(self):
        # uncompressed 32-bit DDS, 8 x 8: the top half grey, the bottom black
        pixels = b"".join(
            struct.pack("<I", 0xFF808080 if y < 4 else 0xFF000000)
            for y in range(8)
            for _x in range(8)
        )
        corners = self.quadrants(splash.convert("splash\\d.dds", dds(8, 8, levels=[pixels])))
        grey = (132, 130, 132)  # 0x80 through 5:6:5 and back, as Dolphin widens it
        self.assertEqual(corners, (grey, grey, (0, 0, 0), (0, 0, 0)))

    def test_list(self):
        self.assertEqual(
            splash.splash_list(["splash/a.gtx", "splash/b.gtx"]), b"splash/a.gtx\nsplash/b.gtx\n"
        )


if __name__ == "__main__":
    unittest.main()

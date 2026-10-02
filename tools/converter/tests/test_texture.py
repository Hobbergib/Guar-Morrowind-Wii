"""Tests for DDS reading and conversion to the Wii's texture formats.

The CMPR layout is also checked against Dolphin's decoder
(VideoCommon/TextureDecoder_Generic.cpp): four DXT1-style 4x4 blocks per
8x8 tile in the order top-left, top-right, bottom-left, bottom-right, colors
big-endian, and the first pixel of each row in the top two bits.
"""

import contextlib
import io
import random
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import guarconv  # noqa: E402
from bsa import write_bsa  # noqa: E402
from texture import (  # noqa: E402
    GX_TF_CMPR,
    GX_TF_RGB5A3,
    GX_TF_RGB565,
    TextureError,
    convert,
    decode_dxt,
    decode_gx_level,
    read_dds,
    read_gtx,
    write_gtx,
    write_png,
)

# ---- building DDS files -------------------------------------------------------


def dds(width, height, fourcc=None, levels=(), bits=32, masks=(0xFF0000, 0xFF00, 0xFF, 0xFF000000)):
    """A DDS file with the given mipmap level payloads."""
    if fourcc:
        pixel_format = struct.pack("<II4s5I", 32, 0x4, fourcc, 0, 0, 0, 0, 0)
    else:
        pixel_format = struct.pack("<II4s5I", 32, 0x40 | 0x1, b"\0\0\0\0", bits, *masks)
    header = struct.pack("<7I", 124, 0x1007 | 0x20000, height, width, 0, 0, len(levels))
    header += b"\0" * 44 + pixel_format + b"\0" * 20
    return b"DDS " + header + b"".join(levels)


def dxt1_block(c0, c1, rows):
    """rows: four lists of four 2-bit indices, left to right."""
    idx = 0
    for y, row in enumerate(rows):
        for x, i in enumerate(row):
            idx |= i << (2 * (y * 4 + x))
    return struct.pack("<HHI", c0, c1, idx)


def random_dxt1_level(rng, width, height):
    blocks = max(1, (width + 3) // 4) * max(1, (height + 3) // 4)
    return bytes(rng.randrange(256) for _ in range(blocks * 8))


def gx_buffer_size(width, height, fmt, levels):
    """A port of libogc's GX_GetTexBufferSize for the formats used here."""
    shift = 3 if fmt == GX_TF_CMPR else 2
    size = 0
    for _ in range(levels):
        tiles_x = (width + (1 << shift) - 1) >> shift
        tiles_y = (height + (1 << shift) - 1) >> shift
        size += tiles_x * tiles_y * 32
        width, height = max(1, width >> 1), max(1, height >> 1)
    return size


# ---- tests --------------------------------------------------------------------


class CmprTests(unittest.TestCase):
    def test_block_layout_matches_the_hardware(self):
        # An 8x8 image: four blocks with distinct colors, left-to-right, top-to-bottom.
        rows = [[0, 1, 2, 3], [3, 2, 1, 0], [0, 0, 1, 1], [2, 2, 3, 3]]
        blocks = [dxt1_block(0xF800 + i, 0x001F, rows) for i in range(4)]
        tex, _ = convert(read_dds(dds(8, 8, b"DXT1", [b"".join(blocks)])))
        self.assertEqual(tex.gx_format, GX_TF_CMPR)
        self.assertEqual(len(tex.data), 32)
        # Block order: top-left, top-right, bottom-left, bottom-right.
        for i in range(4):
            c0, c1 = struct.unpack_from(">HH", tex.data, i * 8)
            self.assertEqual((c0, c1), (0xF800 + i, 0x001F))
        # First pixel of each row in the top two bits.
        self.assertEqual(tex.data[4:8], bytes([0b00011011, 0b11100100, 0b00000101, 0b10101111]))

    def test_decodes_to_the_same_pixels_as_the_dds(self):
        rng = random.Random(7)
        levels = [random_dxt1_level(rng, s, s) for s in (16, 8, 4, 2, 1)]
        image = read_dds(dds(16, 16, b"DXT1", levels))
        tex, _ = convert(image)
        self.assertEqual(tex.levels, 5)
        for level, size in enumerate((16, 8, 4, 2, 1)):
            want = decode_dxt("DXT1", levels[level], size, size)
            _, _, got = decode_gx_level(tex, level)
            for p in range(size * size):
                w, g = want[p * 4 : p * 4 + 4], got[p * 4 : p * 4 + 4]
                self.assertEqual(w[3], g[3], f"level {level} pixel {p} alpha")
                if w[3]:  # transparent texels differ only in their hidden color
                    self.assertEqual(w, g, f"level {level} pixel {p}")

    def test_levels_are_padded_like_gx_expects(self):
        rng = random.Random(1)
        levels = [random_dxt1_level(rng, s, s) for s in (32, 16, 8, 4, 2, 1)]
        tex, _ = convert(read_dds(dds(32, 32, b"DXT1", levels)))
        self.assertEqual(len(tex.data), gx_buffer_size(32, 32, GX_TF_CMPR, 6))

    def test_one_bit_alpha_is_detected(self):
        opaque = dxt1_block(0xFFFF, 0x0000, [[0, 1, 2, 3]] * 4)
        cutout = dxt1_block(0x0000, 0xFFFF, [[0, 1, 2, 3]] * 4)  # c0 <= c1: index 3 is clear
        self.assertFalse(convert(read_dds(dds(4, 4, b"DXT1", [opaque])))[0].has_alpha)
        self.assertTrue(convert(read_dds(dds(4, 4, b"DXT1", [cutout])))[0].has_alpha)


class SixteenBitTests(unittest.TestCase):
    def test_dxt5_with_alpha_becomes_rgb5a3(self):
        rng = random.Random(3)
        blocks = b""
        for _ in range(4):
            alpha = bytes([255, 0]) + bytes(rng.randrange(256) for _ in range(6))
            blocks += alpha + random_dxt1_level(rng, 4, 4)
        image = read_dds(dds(8, 8, b"DXT5", [blocks]))
        tex, _ = convert(image)
        self.assertEqual(tex.gx_format, GX_TF_RGB5A3)
        self.assertTrue(tex.has_alpha)
        self.assertEqual(len(tex.data), gx_buffer_size(8, 8, GX_TF_RGB5A3, 1))

        want = decode_dxt("DXT5", blocks, 8, 8)
        _, _, got = decode_gx_level(tex)
        for p in range(64):
            r, g, b, a = want[p * 4 : p * 4 + 4]
            gr, gg, gb, ga = got[p * 4 : p * 4 + 4]
            self.assertLessEqual(abs(a - ga), 36, f"pixel {p} alpha")  # 3-bit alpha
            if a >= 0x20:  # colors of nearly invisible texels don't matter
                for x, y in ((r, gr), (g, gg), (b, gb)):
                    self.assertLessEqual(abs(x - y), 17, f"pixel {p}")  # 4-bit color

    def test_opaque_uncompressed_becomes_rgb565(self):
        # 4x4 BGRA pixels with full alpha.
        pixels = b"".join(struct.pack("<I", 0xFF000000 | (i * 0x0F0A05)) for i in range(16))
        tex, _ = convert(read_dds(dds(4, 4, levels=[pixels])))
        self.assertEqual(tex.gx_format, GX_TF_RGB565)
        self.assertFalse(tex.has_alpha)
        _, _, got = decode_gx_level(tex)
        for i in range(16):
            v = 0xFF000000 | (i * 0x0F0A05)
            want = ((v >> 16) & 255, (v >> 8) & 255, v & 255)
            for x, y in zip(want, got[i * 4 : i * 4 + 3]):
                self.assertLessEqual(abs(x - y), 8)


def dxt3_block(alphas, c0, c1, indices):
    """alphas: 16 values 0-15; indices: 16 values 0-3, row by row."""
    abits = 0
    for i, a in enumerate(alphas):
        abits |= a << (4 * i)
    idx = 0
    for i, v in enumerate(indices):
        idx |= v << (2 * i)
    return struct.pack("<QHHI", abits, c0, c1, idx)


class DxtAlphaToCmprTests(unittest.TestCase):
    def test_opaque_dxt3_becomes_exact_cmpr(self):
        rng = random.Random(11)
        blocks = b""
        for _ in range(4):
            c0, c1 = sorted((rng.randrange(65536), rng.randrange(65536)))  # c0 < c1: needs a swap
            blocks += dxt3_block([15] * 16, c0, c1, [rng.randrange(4) for _ in range(16)])
        tex, _ = convert(read_dds(dds(8, 8, b"DXT3", [blocks])))
        self.assertEqual(tex.gx_format, GX_TF_CMPR)
        self.assertFalse(tex.has_alpha)
        self.assertEqual(decode_gx_level(tex)[2], decode_dxt("DXT3", blocks, 8, 8))

    def test_cutout_dxt3_becomes_cmpr_with_one_bit_alpha(self):
        rng = random.Random(12)
        blocks = b""
        for _ in range(4):
            alphas = [rng.choice((0, 15)) for _ in range(16)]
            c0, c1 = rng.randrange(65536), rng.randrange(65536)
            blocks += dxt3_block(alphas, c0, c1, [rng.randrange(4) for _ in range(16)])
        tex, _ = convert(read_dds(dds(8, 8, b"DXT3", [blocks])))
        self.assertEqual(tex.gx_format, GX_TF_CMPR)
        self.assertTrue(tex.has_alpha)

        want = decode_dxt("DXT3", blocks, 8, 8)
        got = decode_gx_level(tex)[2]
        for p in range(64):
            self.assertEqual(want[p * 4 + 3], got[p * 4 + 3], f"pixel {p} alpha")
            if want[p * 4 + 3]:
                # In-between colors move to the midpoint: at most a sixth of
                # the endpoint distance, so well under half the full range.
                for c in range(3):
                    self.assertLessEqual(abs(want[p * 4 + c] - got[p * 4 + c]), 43)

    def test_cutout_with_soft_edges_becomes_cmpr(self):
        # Mostly solid or clear, with a few antialiased edge texels (8 of 64).
        blocks = b""
        for b in range(4):
            alphas = [15] * 8 + [0] * 8
            if b < 2:
                alphas[7], alphas[8], alphas[6], alphas[9] = 12, 4, 9, 6
            blocks += dxt3_block(alphas, 0xF800, 0x001F, [0, 1] * 8)
        tex, _ = convert(read_dds(dds(8, 8, b"DXT3", [blocks])))
        self.assertEqual(tex.gx_format, GX_TF_CMPR)
        self.assertTrue(tex.has_alpha)
        self.assertAlmostEqual(tex.soft_alpha, 8 / 64)
        # Soft texels land on the alpha-test threshold's side: 12*17=204 is
        # solid, 4*17=68 is clear.
        # In block 0 (top-left), block texel 7 is image pixel (3, 1) and
        # block texel 8 is (0, 2).
        got = decode_gx_level(tex)[2]
        self.assertEqual(got[(1 * 8 + 3) * 4 + 3], 255)
        self.assertEqual(got[(2 * 8 + 0) * 4 + 3], 0)

    def test_smooth_alpha_stays_rgb5a3(self):
        blocks = dxt3_block(list(range(16)), 0xF800, 0x001F, [0] * 16) * 4
        tex, _ = convert(read_dds(dds(8, 8, b"DXT3", [blocks])))
        self.assertEqual(tex.gx_format, GX_TF_RGB5A3)


class SizeAndFileTests(unittest.TestCase):
    def test_size_cap_uses_smaller_mipmaps(self):
        rng = random.Random(5)
        levels = [random_dxt1_level(rng, s, s) for s in (64, 32, 16)]
        tex, warnings = convert(read_dds(dds(64, 64, b"DXT1", levels)), max_size=16)
        self.assertEqual((tex.width, tex.height, tex.levels), (16, 16, 1))
        self.assertIn("reduced from 64x64 to 16x16", warnings[0])

    def test_size_cap_without_mipmaps_warns(self):
        level = random_dxt1_level(random.Random(2), 64, 64)
        tex, warnings = convert(read_dds(dds(64, 64, b"DXT1", [level])), max_size=16)
        self.assertEqual(tex.width, 64)
        self.assertIn("no smaller mipmaps", warnings[0])

    def test_non_power_of_two_warns(self):
        level = random_dxt1_level(random.Random(2), 12, 8)
        _, warnings = convert(read_dds(dds(12, 8, b"DXT1", [level])))
        self.assertIn("not a power of two", warnings[0])

    def test_gtx_round_trip(self):
        level = random_dxt1_level(random.Random(4), 8, 8)
        tex, _ = convert(read_dds(dds(8, 8, b"DXT1", [level])))
        data = write_gtx(tex)
        self.assertEqual(data[:4], b"GTEX")
        self.assertEqual(len(data), 32 + len(tex.data))  # header keeps data 32-byte aligned
        self.assertEqual(read_gtx(data), tex)

    def test_rejects_unsupported_input(self):
        with self.assertRaises(TextureError):
            read_dds(b"not a dds")
        with self.assertRaises(TextureError):
            read_dds(dds(4, 4, b"ATI2", [b"\0" * 16]))

    def test_png_writer(self):
        png = write_png(2, 1, bytes([255, 0, 0, 255, 0, 255, 0, 128]))
        self.assertEqual(png[:8], b"\x89PNG\r\n\x1a\n")
        idat = png.index(b"IDAT")
        (length,) = struct.unpack(">I", png[idat - 4 : idat])
        self.assertEqual(
            zlib.decompress(png[idat + 4 : idat + 4 + length]),
            b"\0" + bytes([255, 0, 0, 255, 0, 255, 0, 128]),
        )


class CommandTests(unittest.TestCase):
    def test_convert_from_a_bsa_and_preview(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = Path(tmp) / "Data Files"
            data.mkdir()
            (data / "Morrowind.esm").write_bytes(b"")  # marks the install
            level = random_dxt1_level(random.Random(9), 8, 8)
            write_bsa(
                data / "Morrowind.bsa", {"textures\\tx_test.dds": dds(8, 8, b"DXT1", [level])}
            )
            out, png = Path(tmp) / "tx_test.gtx", Path(tmp) / "tx_test.png"
            with contextlib.redirect_stdout(io.StringIO()):
                # The "textures\" prefix is optional.
                self.assertEqual(
                    guarconv.main(
                        ["texture", "convert", "--data", str(data), "tx_test.dds", str(out)]
                    ),
                    0,
                )
                self.assertEqual(guarconv.main(["texture", "preview", str(out), str(png)]), 0)
            self.assertEqual(read_gtx(out.read_bytes()).gx_format, GX_TF_CMPR)
            self.assertEqual(png.read_bytes()[:4], b"\x89PNG")


class CheckCommandTests(unittest.TestCase):
    def test_check_reports_every_texture(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = Path(tmp) / "Data Files"
            data.mkdir()
            (data / "Morrowind.esm").write_bytes(b"")  # marks the install
            good = dds(8, 8, b"DXT1", [random_dxt1_level(random.Random(1), 8, 8)])
            write_bsa(
                data / "Morrowind.bsa",
                {"textures\\good.dds": good, "textures\\bad.dds": b"DDS short"},
            )
            report = io.StringIO()
            with contextlib.redirect_stdout(report), contextlib.redirect_stderr(io.StringIO()):
                status = guarconv.main(["texture", "check", "--data", str(data)])
            self.assertEqual(status, 1)  # one texture failed
            self.assertIn("2 textures", report.getvalue())
            self.assertIn("DXT1 -> CMPR", report.getvalue())
            self.assertIn("FAIL textures\\bad.dds", report.getvalue())


if __name__ == "__main__":
    unittest.main()

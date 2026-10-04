"""Tests for turning the Wii's screenshots into PNGs."""

import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import shots  # noqa: E402


def shot(width, height, pairs, flags=0):
    """A .gsh file: every pixel pair (Y0, Cb, Y1, Cr) from pairs, repeated."""
    body = bytes(pairs) * (width * height // 2)
    return shots.HEADER.pack(shots.MAGIC, width, height, flags, 0, len(body)) + body


def read_png(data):
    """(width, height, rows of RGB bytes) from a PNG with one IDAT chunk."""
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    pos, idat, width, height = 8, b"", 0, 0
    while pos < len(data):
        (length,) = struct.unpack_from(">I", data, pos)
        kind = data[pos + 4 : pos + 8]
        body = data[pos + 8 : pos + 8 + length]
        if kind == b"IHDR":
            width, height = struct.unpack_from(">II", body)
        elif kind == b"IDAT":
            idat += body
        pos += 12 + length
    raw = zlib.decompress(idat)
    stride = width * 3 + 1
    return width, height, [raw[y * stride + 1 : (y + 1) * stride] for y in range(height)]


class ShotTest(unittest.TestCase):
    def test_colors(self):
        # Video-range black and white, and pure red (BT.601: Y 81, Cb 90, Cr 240).
        for pair, rgb in (
            ((16, 128, 16, 128), (0, 0, 0)),
            ((235, 128, 235, 128), (255, 255, 255)),
            ((81, 90, 81, 240), (255, 0, 0)),
        ):
            width, height, rows = read_png(shots.convert(shot(4, 2, pair)))
            self.assertEqual((width, height), (4, 2))
            for channel, want in zip(rows[1][9:12], rgb):
                self.assertAlmostEqual(channel, want, delta=2)

    def test_widescreen_is_stretched(self):
        width, height, _ = read_png(shots.convert(shot(6, 2, (16, 128, 16, 128), flags=1)))
        self.assertEqual((width, height), (8, 2))

    def test_damaged(self):
        with self.assertRaises(ValueError):
            shots.convert(b"GSHT")
        with self.assertRaises(ValueError):
            shots.convert(shot(4, 2, (16, 128, 16, 128))[:-1])

    def test_fetch_moves_them_off_the_card(self):
        with tempfile.TemporaryDirectory() as tmp:
            logs, out = Path(tmp) / "logs", Path(tmp) / "shots"
            logs.mkdir()
            (logs / "shot-001.gsh").write_bytes(shot(4, 2, (16, 128, 16, 128)))
            (logs / "shot-002.gsh").write_bytes(b"GSHT broken")
            (logs / "guar.log").write_text("log")
            out.mkdir()
            (out / "shot-001.png").write_bytes(b"an older one")
            self.assertEqual(shots.fetch(logs, out), 1)
            self.assertFalse((logs / "shot-001.gsh").exists())
            self.assertTrue((logs / "shot-002.gsh").exists())  # left for a look
            self.assertTrue((out / "shot-001-2.png").exists())
            self.assertEqual((out / "shot-001.png").read_bytes(), b"an older one")


if __name__ == "__main__":
    unittest.main()

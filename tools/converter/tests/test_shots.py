"""Tests for turning the Wii's screenshots into PNGs."""

import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import shots  # noqa: E402

BLACK = (16, 128, 16, 128)


def shot(width, height, pairs, flags=0, label=b""):
    """A screenshot: every pixel pair (Y0, Cb, Y1, Cr) from pairs, repeated."""
    body = bytes(pairs) * (width * height // 2)
    header = shots.HEADER.pack(shots.MAGIC, width, height, flags, len(label), len(body))
    return header + body + label


def read_png(data):
    """(width, height, rows of RGB bytes) from a PNG."""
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


def pool(*pictures, slots=3):
    """A shots.bin with these pictures in its first slots."""
    data = bytearray(shots.SLOT_BYTES * slots)
    for i, p in enumerate(pictures):
        data[i * shots.SLOT_BYTES : i * shots.SLOT_BYTES + len(p)] = p
    return bytes(data)


class ShotTest(unittest.TestCase):
    def test_colors(self):
        # Video-range black and white, and pure red (BT.601: Y 81, Cb 90, Cr 240).
        for pair, rgb in (
            (BLACK, (0, 0, 0)),
            ((235, 128, 235, 128), (255, 255, 255)),
            ((81, 90, 81, 240), (255, 0, 0)),
        ):
            picture, label = shots.convert(shot(4, 2, pair))
            width, height, rows = read_png(picture)
            self.assertEqual((width, height, label), (4, 2, ""))
            for channel, want in zip(rows[1][9:12], rgb):
                self.assertAlmostEqual(channel, want, delta=2)

    def test_widescreen_is_stretched(self):
        width, height, _ = read_png(shots.convert(shot(6, 2, BLACK, flags=1))[0])
        self.assertEqual((width, height), (8, 2))

    def test_label(self):
        self.assertEqual(
            shots.convert(shot(4, 2, BLACK, label=b"perf at 3, -11"))[1], "perf at 3, -11"
        )

    def test_damaged(self):
        with self.assertRaises(ValueError):
            shots.convert(b"GSHT")
        with self.assertRaises(ValueError):
            shots.convert(shot(4, 2, BLACK)[:-1])

    def test_files_are_fetched_and_the_pool_made(self):
        with tempfile.TemporaryDirectory() as tmp:
            logs, out = Path(tmp) / "logs", Path(tmp) / "shots"
            logs.mkdir()
            (logs / "shot-001.gsh").write_bytes(shot(4, 2, BLACK))
            (logs / "shot-002.gsh").write_bytes(b"GSHT broken")
            (logs / "guar.log").write_text("log")
            out.mkdir()
            (out / "shot-004.png").write_bytes(b"an older one")
            self.assertEqual(shots.fetch(logs, out), 1)
            self.assertFalse((logs / "shot-001.gsh").exists())
            self.assertTrue((logs / "shot-002.gsh").exists())  # left for a look
            self.assertTrue((out / "shot-005.png").exists())
            self.assertEqual((out / "shot-004.png").read_bytes(), b"an older one")
            made = (logs / shots.POOL).read_bytes()
            self.assertEqual(len(made), shots.SLOT_BYTES * shots.POOL_SLOTS)
            self.assertEqual(made.count(0), len(made))

    def test_pool_slots_are_fetched_in_order_and_emptied(self):
        with tempfile.TemporaryDirectory() as tmp:
            logs, out = Path(tmp) / "logs", Path(tmp) / "shots"
            logs.mkdir()
            (logs / shots.POOL).write_bytes(
                pool(shot(4, 2, BLACK, label=b"first"), shot(6, 2, BLACK, label=b"second"))
            )
            self.assertEqual(shots.fetch(logs, out), 2)
            self.assertEqual(read_png((out / "shot-001.png").read_bytes())[0], 4)
            self.assertEqual(read_png((out / "shot-002.png").read_bytes())[0], 6)
            data = (logs / shots.POOL).read_bytes()
            self.assertEqual(len(data), shots.SLOT_BYTES * 3)  # kept, emptied
            for slot in range(3):
                start = slot * shots.SLOT_BYTES
                self.assertNotEqual(data[start : start + 4], shots.MAGIC)
            self.assertEqual(shots.fetch(logs, out), 0)


if __name__ == "__main__":
    unittest.main()

"""Tests for fetching the Wii's screenshots (PNG files) to the PC."""

from __future__ import annotations

import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import shots  # noqa: E402


def png(text: bytes | None = None) -> bytes:
    """A 1x1 PNG, with a Description if text is given, as the Wii writes."""

    def chunk(kind: bytes, body: bytes) -> bytes:
        return (
            struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
        )

    out = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 1, 1, 8, 2, 0, 0, 0))
    if text is not None:
        out += chunk(b"tEXt", b"Description\0" + text)
    return out + chunk(b"IDAT", zlib.compress(b"\0\0\0\0")) + chunk(b"IEND", b"")


class ShotTest(unittest.TestCase):
    def test_description(self):
        self.assertEqual(shots.description(png(b"perf at 3, -11")), "perf at 3, -11")
        self.assertEqual(shots.description(png()), "")
        self.assertEqual(shots.description(b"\x89PNG"), "")

    def test_moved_and_numbered_on(self):
        with tempfile.TemporaryDirectory() as tmp:
            guar, out = Path(tmp) / "guar", Path(tmp) / "shots"
            (guar / "screenshots").mkdir(parents=True)
            (guar / "logs").mkdir()
            (guar / "logs" / "shots.bin").write_bytes(bytes(16))
            (guar / "screenshots" / "shot-001.png").write_bytes(png(b"shot"))
            (guar / "screenshots" / "shot-002.png").write_bytes(png(b"F12"))
            out.mkdir()
            (out / "shot-007.png").write_bytes(b"older")
            self.assertEqual(shots.fetch(guar, out), 2)
            self.assertEqual(shots.on_card(guar), [])
            self.assertFalse((guar / "logs" / "shots.bin").exists())
            self.assertEqual(shots.description((out / "shot-008.png").read_bytes()), "shot")
            self.assertEqual(shots.description((out / "shot-009.png").read_bytes()), "F12")

    def test_nothing_on_the_card(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.assertEqual(shots.fetch(Path(tmp), Path(tmp) / "shots"), 0)
            self.assertFalse((Path(tmp) / "shots").exists())


if __name__ == "__main__":
    unittest.main()

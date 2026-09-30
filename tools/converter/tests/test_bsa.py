"""Round-trip tests for the BSA reader.

These only prove the reader and the test writer agree with each other.
Also check the reader against a real Morrowind.bsa (see the README).
"""

import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from bsa import BsaArchive, BsaError, write_bsa  # noqa: E402


class BsaRoundTrip(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.path = Path(self.tmp.name) / "test.bsa"
        self.files = {
            "meshes\\f\\flora_tree_01.nif": b"NIF" * 100,
            "Textures/TX_Rock_01.dds": b"DDS " + bytes(range(256)),
            "icons\\empty.tga": b"",
        }
        write_bsa(self.path, self.files)

    def tearDown(self):
        self.tmp.cleanup()

    def test_lists_all_files(self):
        archive = BsaArchive(self.path)
        self.assertEqual(len(archive), 3)

    def test_names_are_normalized(self):
        archive = BsaArchive(self.path)
        self.assertIsNotNone(archive.find("textures\\tx_rock_01.dds"))
        self.assertIsNotNone(archive.find("TEXTURES/TX_ROCK_01.DDS"))

    def test_reads_contents(self):
        archive = BsaArchive(self.path)
        for name, data in self.files.items():
            self.assertEqual(archive.read(name), data)

    def test_rejects_wrong_version(self):
        bad = Path(self.tmp.name) / "bad.bsa"
        bad.write_bytes(b"\x00\x00\x00\x00" + b"\x00" * 8)
        with self.assertRaises(BsaError):
            BsaArchive(bad)


if __name__ == "__main__":
    unittest.main()

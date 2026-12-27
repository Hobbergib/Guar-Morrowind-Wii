"""Tests for the pack file writer and reader, and pack build."""

import contextlib
import io
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import guarconv  # noqa: E402
import pack  # noqa: E402
from esm import Header, write_content_file  # noqa: E402
from pack import (  # noqa: E402
    HEADER_SIZE,
    INDEX_ENTRY,
    PackError,
    PackReader,
    PackWriter,
    name_hash,
)
from test_nif import barrel  # noqa: E402
from test_texture import dds  # noqa: E402


class HashTest(unittest.TestCase):
    def test_fnv1a_64(self):
        # Published FNV-1a test values; core/pack.c must give the same.
        self.assertEqual(name_hash(""), 0xCBF29CE484222325)
        self.assertEqual(name_hash("a"), 0xAF63DC4C8601EC8C)
        self.assertEqual(name_hash("foobar"), 0x85944171F73967E8)

    def test_names_are_normalized(self):
        self.assertEqual(name_hash("Meshes\\O\\Barrel.GMD"), name_hash("meshes/o/barrel.gmd"))


class PackTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self._tmp.name)

    def tearDown(self):
        self._tmp.cleanup()

    def test_round_trip_and_layout(self):
        writer = PackWriter()
        files = {f"textures/t{i}.gtx": bytes([i]) * (i * 7 + 1) for i in range(20)}
        for name, data in files.items():
            writer.add(name, data)
        path = self.dir / "guar.pak"
        writer.write(path)

        raw = path.read_bytes()
        self.assertEqual(raw[:4], b"GPAK")
        count, index_offset = struct.unpack_from(">II", raw, 8)
        self.assertEqual((count, index_offset), (20, HEADER_SIZE))
        hashes = [
            INDEX_ENTRY.unpack_from(raw, index_offset + i * INDEX_ENTRY.size)[0]
            for i in range(count)
        ]
        self.assertEqual(hashes, sorted(hashes))  # the engine binary-searches them

        reader = PackReader(path)
        for name, data in files.items():
            self.assertEqual(reader.read(name.upper()), data)
            self.assertEqual(reader.find(name).offset % 32, 0)
        self.assertIsNone(reader.find("textures/none.gtx"))

    def test_duplicate_names(self):
        writer = PackWriter()
        writer.add("a/b.gmd", b"1")
        with self.assertRaisesRegex(PackError, "twice"):
            writer.add("A\\B.gmd", b"2")

    def test_hash_collision_is_refused(self):
        writer = PackWriter()
        writer.add("one", b"1")
        writer.add("two", b"2")
        with mock.patch.object(pack, "name_hash", lambda name: 7):
            with self.assertRaisesRegex(PackError, "same hash"):
                writer.write(self.dir / "x.pak")

    def test_failed_write_leaves_nothing(self):
        writer = PackWriter()
        writer.add("good", b"1")
        writer.files["bad"] = None  # breaks halfway through writing
        with self.assertRaises(TypeError):
            writer.write(self.dir / "x.pak")
        self.assertEqual(list(self.dir.iterdir()), [])

    def test_not_a_pack(self):
        (self.dir / "x.pak").write_bytes(b"GTEX" + bytes(64))
        with self.assertRaisesRegex(PackError, "not a Guar pack"):
            PackReader(self.dir / "x.pak")


class BuildTest(unittest.TestCase):
    def test_build_info_and_list(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = Path(tmp) / "Data Files"
            (data / "meshes" / "o").mkdir(parents=True)
            (data / "textures").mkdir()
            write_content_file(data / "Morrowind.esm", Header(), [])
            (data / "meshes" / "o" / "barrel.nif").write_bytes(barrel())
            pixels = bytes([0, 0, 255, 255]) * 64
            (data / "textures" / "tx_barrel_01.dds").write_bytes(dds(8, 8, None, [pixels]))
            out = Path(tmp) / "out" / "guar.pak"
            report = io.StringIO()
            with contextlib.redirect_stdout(report), contextlib.redirect_stderr(io.StringIO()):
                status = guarconv.main(["pack", "build", "--data", str(data), "--out", str(out)])
            self.assertEqual(status, 0, report.getvalue())
            self.assertIn("1 models, 1 textures", report.getvalue())

            reader = PackReader(out)
            self.assertEqual(reader.read("pack/models.txt"), b"meshes/o/barrel.gmd\n")
            self.assertIn(b"profile: vanilla", reader.read("pack/info.txt"))
            self.assertEqual(reader.read("meshes/o/barrel.gmd")[:4], b"GMDL")
            self.assertEqual(reader.read("textures/tx_barrel_01.gtx")[:4], b"GTEX")

            report = io.StringIO()
            with contextlib.redirect_stdout(report):
                guarconv.main(["pack", "info", str(out)])
                guarconv.main(["pack", "list", str(out), "barrel"])
            # with pack/cells.txt (empty), actors.txt, globals.txt (empty), startscripts.txt
            # and startedscripts.txt (empty)
            self.assertIn(
                "24 files", report.getvalue()
            )  # with farrefs, items, extnames.txt, 3 dialogue files, 3 menu fonts, MysticCards
            self.assertIn("meshes/o/barrel.gmd", report.getvalue())


if __name__ == "__main__":
    unittest.main()

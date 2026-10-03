"""Tests for cells in the pack (.gcl files)."""

import contextlib
import io
import math
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import cells  # noqa: E402
import guarconv  # noqa: E402
from esm import Header, Record, write_content_file, zstring  # noqa: E402
from pack import PackReader  # noqa: E402
from test_loadorder import exterior, named, sub  # noqa: E402
from test_nif import barrel  # noqa: E402
from test_texture import dds  # noqa: E402


def placed(number, obj, pos=(0.0, 0.0, 0.0), rot=(0.0, 0.0, 0.0), scale=None, door_to=None):
    group = [
        sub("FRMR", struct.pack("<I", number)),
        sub("NAME", zstring(obj)),
    ]
    if scale is not None:
        group.append(sub("XSCL", struct.pack("<f", scale)))
    if door_to is not None:
        name, dest_pos, dest_yaw = door_to
        group.append(sub("DODT", struct.pack("<6f", *dest_pos, 0.0, 0.0, dest_yaw)))
        group.append(sub("DNAM", zstring(name)))
    group.append(sub("DATA", struct.pack("<6f", *pos, *rot)))
    return group


def interior_with_light(name, ambient, sunlight, *refs):
    subs = [
        sub("NAME", zstring(name)),
        sub("DATA", struct.pack("<Iii", 1, 0, 0)),
        sub("AMBI", struct.pack("<IIIf", ambient, sunlight, 0x00102030, 0.5)),
    ]
    for r in refs:
        subs.extend(r)
    return Record("CELL", 0, subs)


class RotationTest(unittest.TestCase):
    def test_z_turns_clockwise_seen_from_above(self):
        # OpenMW turns objects about -Z: a quarter turn takes +X to -Y.
        r = cells.rotation_matrix((0.0, 0.0, math.pi / 2), actor=False)
        x_axis = [r[i][0] for i in range(3)]
        for got, want in zip(x_axis, (0.0, -1.0, 0.0)):
            self.assertAlmostEqual(got, want)

    def test_order_z_then_y_then_x(self):
        rot = (0.3, -0.7, 1.1)
        r = cells.rotation_matrix(rot, actor=False)
        # Apply the three turns one by one to a vector, Z first.
        v = [1.0, 2.0, 3.0]
        for axis, angle in ((2, rot[2]), (1, rot[1]), (0, rot[0])):
            a = -angle
            c, s = math.cos(a), math.sin(a)
            i, j = [(1, 2), (2, 0), (0, 1)][axis]
            v[i], v[j] = c * v[i] - s * v[j], s * v[i] + c * v[j]
        got = [sum(r[i][k] * [1.0, 2.0, 3.0][k] for k in range(3)) for i in range(3)]
        for a, b in zip(got, v):
            self.assertAlmostEqual(a, b)

    def test_actors_only_turn_about_z(self):
        self.assertEqual(
            cells.rotation_matrix((0.5, 0.5, 0.0), actor=True),
            cells.rotation_matrix((0.0, 0.0, 0.0), actor=False),
        )

    def test_place_scales_and_moves_the_sphere(self):
        p = cells.place((10.0, 20.0, 30.0), (0.0, 0.0, 0.0), 2.0, False, (1.0, 0.0, 0.0), 5.0)
        self.assertEqual(p.center, (12.0, 20.0, 30.0))
        self.assertEqual(p.radius, 10.0)
        self.assertEqual(p.matrix[0], [2.0, 0.0, 0.0, 10.0])


class BrightnessTest(unittest.TestCase):
    def test_dark_ambient_brightened(self):
        self.assertEqual(cells._brighten((0, 0, 0, 255)), (20, 20, 20, 255))
        r, g, b, _ = cells._brighten((10, 0, 0, 255))
        self.assertGreater(r, 10)
        self.assertEqual((g, b), (0, 0))

    def test_bright_enough_kept(self):
        self.assertEqual(cells._brighten((80, 80, 80, 255)), (80, 80, 80, 255))


class PackCellsTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        tmp = Path(self._tmp.name)
        self.data = tmp / "Data Files"
        (self.data / "meshes" / "o").mkdir(parents=True)
        (self.data / "textures").mkdir()
        (self.data / "meshes" / "o" / "barrel.nif").write_bytes(barrel())
        pixels = bytes([0, 0, 255, 255]) * 64
        (self.data / "textures" / "tx_barrel_01.dds").write_bytes(dds(8, 8, None, [pixels]))
        records = [
            named("CONT", "barrel_01", sub("MODL", zstring("o\\Barrel.nif"))),
            named("CREA", "rat", sub("MODL", zstring("r\\rat.nif"))),  # not in the pack
            named("DOOR", "door", sub("MODL", zstring("o\\Barrel.nif"))),
            named("LEVC", "random_rat"),  # no model
            interior_with_light(
                "Seyda Neen, Shop",
                0x00000000,
                0x00FF8040,
                placed(1, "barrel_01", (100.0, 0.0, 0.0), scale=2.0),
                placed(2, "barrel_01", (200.0, 0.0, 0.0), rot=(0.0, 0.0, math.pi)),
                placed(3, "rat"),
                placed(4, "random_rat"),
            ),
            exterior(
                -2,
                -9,
                placed(5, "door", door_to=("Seyda Neen, Shop", (1.0, 2.0, 3.0), 0.5)),
            ),
            exterior(5, 5),
        ]
        write_content_file(self.data / "Morrowind.esm", Header(), records)
        self.pack = tmp / "guar.pak"
        self.out = io.StringIO()
        with contextlib.redirect_stdout(self.out), contextlib.redirect_stderr(io.StringIO()):
            status = guarconv.main(
                ["pack", "build", "--data", str(self.data), "--out", str(self.pack)]
            )
        self.assertEqual(status, 0)
        self.reader = PackReader(self.pack)

    def tearDown(self):
        self._tmp.cleanup()

    def test_interior(self):
        gcl = cells.read_gcl(self.reader.read("cells/int/seyda neen, shop.gcl"))
        self.assertEqual(gcl["version"], 1)
        self.assertEqual(
            gcl["flags"],
            cells.GCL_FLAG_INTERIOR | cells.GCL_FLAG_HAS_ENTRANCE | cells.GCL_FLAG_HAS_LIGHTING,
        )
        self.assertEqual(gcl["models"], [("meshes/o/barrel.gmd", 0, 2)])
        first, second = gcl["refs"]
        self.assertAlmostEqual(first[0], 2.0)  # scaled
        self.assertEqual(first[3], 100.0)  # x translation
        self.assertAlmostEqual(second[0], -1.0)  # half a turn
        self.assertEqual(gcl["start"], (1.0, 2.0, 3.0))  # where the door leads
        self.assertAlmostEqual(gcl["yaw"], 0.5)
        self.assertEqual(gcl["ambient"], (20, 20, 20, 255))  # black, brightened as OpenMW does
        self.assertEqual(gcl["sunlight"], (0x40, 0x80, 0xFF, 255))
        self.assertAlmostEqual(gcl["fog_density"], 0.5)

    def test_exterior_and_empty_cells(self):
        gcl = cells.read_gcl(self.reader.read("cells/ext/-2,-9.gcl"))
        self.assertEqual(gcl["flags"], 0)
        self.assertEqual(len(gcl["refs"]), 1)
        self.assertIsNone(self.reader.find("cells/ext/5,5.gcl"))  # nothing to draw

    def test_cells_list(self):
        text = self.reader.read(cells.CELLS_LIST_NAME).decode("latin-1")
        self.assertEqual(
            text,
            "ext\tcells/ext/-2,-9.gcl\t-2,-9\n"
            "int\tcells/int/seyda neen, shop.gcl\tSeyda Neen, Shop\n",
        )
        self.assertRegex(
            self.out.getvalue(),
            r"cells: 1 interiors and 1 exteriors, 3 placed objects, in \d+ s; 1 more",
        )

    def test_refs_32_byte_aligned(self):
        data = self.reader.read("cells/int/seyda neen, shop.gcl")
        refs_offset = cells.GCL_HEADER.unpack_from(data)[6]
        self.assertEqual(refs_offset % 32, 0)
        self.assertEqual(len(data), refs_offset + 2 * cells.GCL_REF.size)


if __name__ == "__main__":
    unittest.main()

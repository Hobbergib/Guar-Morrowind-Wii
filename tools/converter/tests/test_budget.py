"""Tests for the budget report."""

import contextlib
import io
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import budget  # noqa: E402
import guarconv  # noqa: E402
from esm import ContentFile, Header, write_content_file, zstring  # noqa: E402
from loadorder import merge  # noqa: E402
from pack import PackReader  # noqa: E402
from test_actors import beast, beast_kf  # noqa: E402
from test_loadorder import exterior, interior, named, ref, sub  # noqa: E402
from test_nif import barrel  # noqa: E402
from test_skin import two_bone_model  # noqa: E402
from test_terrain import land, ltex  # noqa: E402
from test_texture import dds  # noqa: E402


class BudgetTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        tmp = Path(self._tmp.name)
        self.data = tmp / "Data Files"
        (self.data / "meshes" / "o").mkdir(parents=True)
        (self.data / "textures").mkdir()
        (self.data / "meshes" / "o" / "barrel.nif").write_bytes(barrel())
        (self.data / "meshes" / "r").mkdir()
        rat = two_bone_model([(0, 1.0), (1, 1.0)], [(2, 1.0), (3, 1.0)])
        (self.data / "meshes" / "r" / "rat.nif").write_bytes(rat)
        (self.data / "meshes" / "r" / "xguar.nif").write_bytes(beast())
        (self.data / "meshes" / "r" / "xguar.kf").write_bytes(beast_kf())
        pixels = bytes([0, 0, 255, 255]) * 64
        (self.data / "textures" / "tx_barrel_01.dds").write_bytes(dds(8, 8, None, [pixels]))
        (self.data / "textures" / "tx_ground.dds").write_bytes(dds(8, 8, None, [pixels]))
        records = [
            ltex("ground", 0, "tx_ground.dds"),
            land(1, 0, vtex=[1] * 256),
            named("CONT", "barrel_01", sub("MODL", zstring("o\\Barrel.nif"))),
            named(
                "CREA", "rat", sub("MODL", zstring("r\\rat.nif"))
            ),  # skinned: waits for animation
            named("CREA", "guar", sub("MODL", zstring("r\\guar.nif"))),  # placed, animated
            named(  # one of a levelled list, or nobody
                "LEVC",
                "random_rat",
                *(sub("NNAM", b"\0"), sub("CNAM", zstring("Rat")), sub("INTV", b"\1\0")),
            ),
            named("LEVC", "nobody"),
            named("LIGH", "glow"),  # no model
            interior("Seyda Neen, Shop", ref(1, "barrel_01"), ref(2, "barrel_01"), ref(3, "rat")),
            exterior(
                *(0, 0, ref(4, "barrel_01"), ref(5, "random_rat"), ref(7, "nobody"), ref(8, "glow"))
            ),
            exterior(1, 0, ref(6, "barrel_01")),
            exterior(5, 5),
            exterior(9, 9, ref(9, "guar"), ref(10, "barrel_01"), ref(11, "guar")),
        ]
        write_content_file(self.data / "Morrowind.esm", Header(), records)
        self.pack = tmp / "guar.pak"
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            status = guarconv.main(
                ["pack", "build", "--data", str(self.data), "--out", str(self.pack)]
            )
        self.assertEqual(status, 0)

    def tearDown(self):
        self._tmp.cleanup()

    def test_costs(self):
        reader = PackReader(self.pack)
        world = merge([ContentFile.load(self.data / "Morrowind.esm")])
        cells = {c.key: c for c in budget.cell_costs(world, reader, guarconv._cell_label)}
        model = reader.find("meshes/o/barrel.gmd").size
        texture = reader.find("textures/tx_barrel_01.gtx").size

        shop = cells[("CELL", "int", "seyda neen, shop")]
        self.assertIsNotNone(reader.find("meshes/r/rat.gmd"))  # converted, but not placed yet
        self.assertEqual((shop.refs, shop.drawn, shop.not_converted), (3, 2, 1))
        self.assertEqual(shop.draw_calls, 2)  # one batch per barrel
        self.assertEqual(shop.triangles, 4)
        self.assertEqual(shop.memory, model + texture)  # shared, so counted once

        here = cells[("CELL", "ext", 0, 0)]
        self.assertEqual((here.refs, here.no_model, here.not_converted), (3, 1, 1))
        self.assertEqual(here.memory, model + texture)
        self.assertEqual(here.draw_calls_3x3, 2)  # its barrel and its neighbor's
        cell_file = reader.find("cells/ext/0,0.gcl").size
        self.assertEqual(here.memory_slot, cell_file + budget.SLOT_TABLES)  # no land here

        # The neighbor has land: its ground texture counts with its models,
        # and its land file and mesh with its slot.
        ground = reader.find("textures/tx_ground.gtx").size
        land_file = reader.find("terrain/1,0.gtr").size
        there = cells[("CELL", "ext", 1, 0)]
        self.assertEqual(there.memory, model + texture + ground)
        self.assertEqual(
            there.memory_slot,
            reader.find("cells/ext/1,0.gcl").size
            + land_file
            + budget.SLOT_LAND_MESH
            + budget.SLOT_TABLES,
        )
        # The 3x3 counts the barrel shared by both cells once.
        self.assertEqual(here.memory_3x3, model + texture + ground)
        far = cells[("CELL", "ext", 5, 5)]
        self.assertEqual((far.memory, far.memory_3x3), (0, 0))

        # Someone lives there: a copy of the three objects, and each one's
        # state and pose (a matrix for its one bone with something on it).
        lived_in = cells[("CELL", "ext", 9, 9)]
        self.assertEqual(
            lived_in.memory_slot,
            reader.find("cells/ext/9,9.gcl").size
            + budget.SLOT_TABLES
            + 3 * budget.SLOT_MOVED
            + 2 * (budget.SLOT_ACTOR + budget.SLOT_TASK + budget.SLOT_ENVELOPE),
        )

    def test_command(self):
        report = io.StringIO()
        with contextlib.redirect_stdout(report), contextlib.redirect_stderr(io.StringIO()):
            status = guarconv.main(
                ["budget", "--data", str(self.data), "--pack", str(self.pack), "--budget-mb", "1"]
            )
        text = report.getvalue()
        self.assertEqual(status, 0)
        self.assertIn("5 cells (1 interiors, 4 exteriors), 10 placed objects: 7 drawn", text)
        self.assertIn('coc "Seyda Neen, Shop"', text)
        self.assertIn("Over 1.0 MB: 0 cells", text)
        self.assertIn("Exterior cells over the Wii's 1 MB slot: 0", text)
        self.assertIn("Over the Wii's 18 MB asset cache (an interior, or the 3x3 around an", text)

    def test_models_in(self):
        reader = PackReader(self.pack)
        world = merge([ContentFile.load(self.data / "Morrowind.esm")])
        models = budget.model_costs(reader)
        cells = budget.cell_costs(world, reader, guarconv._cell_label, models)
        by_key = {c.key: c for c in cells}
        shop = budget.models_in(cells, by_key[("CELL", "int", "seyda neen, shop")], models)
        self.assertEqual(
            [(name, count) for name, count, _cost in shop], [("meshes/o/barrel.gmd", 2)]
        )
        self.assertEqual(shop[0][2].triangles, 2)
        # An exterior counts its 3x3: its own barrel and its neighbor's.
        here = budget.models_in(cells, by_key[("CELL", "ext", 0, 0)], models)
        self.assertEqual(
            [(name, count) for name, count, _cost in here], [("meshes/o/barrel.gmd", 2)]
        )

    def test_cell_command(self):
        report = io.StringIO()
        with contextlib.redirect_stdout(report), contextlib.redirect_stderr(io.StringIO()):
            status = guarconv.main(
                ["budget", "--data", str(self.data), "--pack", str(self.pack), "--cell", "-1", "0"]
            )
        self.assertEqual(status, 1)  # nothing at -1, 0
        report = io.StringIO()
        with contextlib.redirect_stdout(report), contextlib.redirect_stderr(io.StringIO()):
            status = guarconv.main(
                ["budget", "--data", str(self.data), "--pack", str(self.pack), "--cell", "0", "0"]
            )
        text = report.getvalue()
        self.assertEqual(status, 0)
        self.assertIn("Models in the 3x3 around wilderness (exterior 0, 0)", text)
        self.assertIn("4 triangles (", text)
        self.assertIn("and 2 draw calls in 2 placed objects", text)
        self.assertIn("meshes/o/barrel.gmd", text)
        self.assertIn("region: none", text)
        self.assertIn("snowy cells in the 3x3: 0 of 9", text)
        self.assertNotIn("See-through parts", text)
        report = io.StringIO()
        with contextlib.redirect_stdout(report), contextlib.redirect_stderr(io.StringIO()):
            guarconv.main(
                [
                    "budget",
                    "--data",
                    str(self.data),
                    "--pack",
                    str(self.pack),
                    "--cell",
                    "0",
                    "0",
                    "--alpha",
                ]
            )
        alpha = report.getvalue()
        self.assertIn("See-through parts (alpha), the models with the most triangles first:", alpha)
        self.assertIn(
            "textures/tx_barrel_01.gtx: blend SRC_ALPHA/INV_SRC_ALPHA, test GREATER", alpha
        )
        self.assertIn("RGB565; by level (width: texels shown, their brightness): 8: 100%", alpha)
        report = io.StringIO()
        with contextlib.redirect_stdout(report), contextlib.redirect_stderr(io.StringIO()):
            status = guarconv.main(
                [
                    "budget",
                    "--data",
                    str(self.data),
                    "--pack",
                    str(self.pack),
                    "--cell",
                    "seyda",
                    "neen,",
                    "shop",
                ]
            )
        self.assertEqual(status, 0)
        self.assertIn("Models in Seyda Neen, Shop (interior)", report.getvalue())

    def test_model_names(self):
        self.assertEqual(budget.model_pack_name("x\\Ex_A.NIF"), "meshes/x/ex_a.gmd")
        self.assertEqual(budget.model_pack_name("meshes\\o\\b.nif"), "meshes/o/b.gmd")


if __name__ == "__main__":
    unittest.main()

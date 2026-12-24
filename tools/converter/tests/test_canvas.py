"""Tests for canvas.py: which placed painting pack build gives its own canvas,
and the copy of its model that carries it."""

import contextlib
import io
import os
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import canvas  # noqa: E402
import guarconv  # noqa: E402
from mesh import (  # noqa: E402
    MeshError,
    build_model,
    flatten_model,
    gmd_texture_names,
    rename_gmd_texture,
    write_gmd,
)
from nif import read_nif  # noqa: E402
from pack import PackWriter  # noqa: E402
from test_mesh import barrel  # noqa: E402
from texture import (  # noqa: E402
    GX_TF_CMPR,
    GX_TF_RGB5A3,
    GxTexture,
    decode_gx_level,
    read_gtx,
    write_gtx,
)

WOOD = "textures/tx_wood.gtx"


def models(**kw):
    return {f"meshes/f/{name}.gmd": textures for name, textures in kw.items()}


def placed(**kw):
    return {f"meshes/f/{name}.gmd": spots for name, spots in kw.items()}


def spot(cell, ordinary=True, ref=1):
    return (cell, ordinary, ref, (1.0, 2.0, 3.0))


class PickTest(unittest.TestCase):
    def test_one_copy_of_a_painting_inside_an_ordinary_building(self):
        m = models(
            furn_painting_01=[WOOD, "textures/tx_painting_ship.gtx"],
            furn_table=[WOOD],
        )
        p = placed(
            furn_painting_01=[
                spot("Mournhold, Great Bazaar", ordinary=False),  # a square: never
                spot("Balmora, Guild", ref=4),
                spot("Vivec, Hall", ref=9),
            ],
            furn_table=[spot("Balmora, Guild")],
        )
        s = canvas.pick(m, p)
        self.assertEqual(
            (s.texture, s.model), ("textures/tx_painting_ship.gtx", "meshes/f/furn_painting_01.gmd")
        )
        self.assertIn(s.cell, ("Balmora, Guild", "Vivec, Hall"))
        self.assertEqual(canvas.pick(m, p), s)  # the same every time

    def test_a_painting_before_a_tapestry_before_a_banner(self):
        m = models(
            furn_banner_01=["textures/tx_banner_01.gtx"],
            furn_de_tapestry_01=["textures/tx_tapestry_01.gtx"],
            furn_portrait_lord=[WOOD, "textures/tx_lord.gtx"],
            furn_table=[WOOD],
        )
        p = placed(
            furn_banner_01=[spot("A")],
            furn_de_tapestry_01=[spot("A")],
            furn_portrait_lord=[spot("B")],
        )
        s = canvas.pick(m, p)
        # the canvas: not the wood a table uses too
        self.assertEqual(
            (s.model, s.texture), ("meshes/f/furn_portrait_lord.gmd", "textures/tx_lord.gtx")
        )
        del m["meshes/f/furn_portrait_lord.gmd"]
        self.assertEqual(canvas.pick(m, p).model, "meshes/f/furn_de_tapestry_01.gmd")
        del m["meshes/f/furn_de_tapestry_01.gmd"]
        self.assertEqual(canvas.pick(m, p).model, "meshes/f/furn_banner_01.gmd")

    def test_nothing_without_a_canvas_or_a_place_inside(self):
        m = models(furn_painting_01=[WOOD], furn_table=[WOOD])  # only shared wood
        p = placed(furn_painting_01=[spot("A")], furn_table=[spot("A")])
        self.assertIsNone(canvas.pick(m, p))
        m = models(furn_banner_01=["textures/tx_banner_01.gtx"])
        self.assertIsNone(canvas.pick(m, placed(furn_banner_01=[spot("-2,-9", ordinary=False)])))


class NamesTest(unittest.TestCase):
    def test_free_names_keep_the_length(self):
        taken = {"textures/tx_banner_01.gtx", "textures/tx_banner_00.gtx"}
        name = canvas.free_name("textures/tx_banner_01.gtx", taken)
        self.assertEqual(len(name), len("textures/tx_banner_01.gtx"))
        self.assertNotIn(name, taken)

    def test_renaming_a_models_texture(self):
        gmd = write_gmd(build_model(flatten_model(read_nif(barrel()))))
        self.assertEqual(gmd_texture_names(gmd), ["Tx_Barrel_01.tga"])
        out = rename_gmd_texture(gmd, "tx_barrel_01.tga", "tx_barrel_0c.tga")
        self.assertEqual(gmd_texture_names(out), ["tx_barrel_0c.tga"])
        self.assertEqual(len(out), len(gmd))
        with self.assertRaises(MeshError):
            rename_gmd_texture(gmd, "Tx_Barrel_01.tga", "longer_name.tga")
        with self.assertRaises(MeshError):
            rename_gmd_texture(gmd, "tx_other_01.tga", "tx_other_0c.tga")


class TextureTest(unittest.TestCase):
    def test_opaque_canvases_are_cmpr(self):
        tex = read_gtx(canvas.texture(None))
        self.assertEqual((tex.gx_format, tex.width, tex.height), (GX_TF_CMPR, 128, 128))
        self.assertFalse(tex.has_alpha)

    def test_a_see_through_canvas_keeps_its_shape(self):
        # an 8x8 original, clear on its left half
        rgba = bytes(
            v for y in range(8) for x in range(8) for v in (90, 60, 30, 0 if x < 4 else 255)
        )
        from texture import rgba_level_to_16bit

        original = GxTexture(
            8, 8, GX_TF_RGB5A3, 1, True, rgba_level_to_16bit(rgba, 8, 8, GX_TF_RGB5A3)
        )
        tex = read_gtx(canvas.texture(write_gtx(original)))
        self.assertEqual((tex.gx_format, tex.width, tex.has_alpha), (GX_TF_RGB5A3, 128, True))
        w, h, out = decode_gx_level(tex, 0)
        self.assertEqual(out[(10 * w + 10) * 4 + 3], 0)  # left: clear
        self.assertEqual(out[(10 * w + 100) * 4 + 3], 255)  # right: solid
        self.assertNotEqual(out[(10 * w + 100) * 4 : (10 * w + 100) * 4 + 3], bytes(3))


class PackBuildTest(unittest.TestCase):
    def test_one_object_gets_a_copy(self):
        gmd = write_gmd(build_model(flatten_model(read_nif(barrel()))))
        gmd = rename_gmd_texture(gmd, "Tx_Barrel_01.tga", "textures/p_1.gtx")  # as long
        texture = gmd_texture_names(gmd)[0]
        writer = PackWriter()
        writer.add("meshes/f/furn_painting_01.gmd", gmd)
        writer.add(texture, write_gtx(read_gtx(canvas.texture(None))))
        bounds = {"meshes/f/furn_painting_01.gmd": ((0.0, 0.0, 0.0), 10.0)}
        m = {"meshes/f/furn_painting_01.gmd": [texture]}
        world = object()
        p = {"meshes/f/furn_painting_01.gmd": [spot("Seyda Neen, Arrille's Tradehouse", ref=7)]}
        err = io.StringIO()
        with (
            mock.patch.object(guarconv.cells, "placements_by_model", return_value=p),
            mock.patch.dict(os.environ, {"GUAR_CANVAS": "1"}),
            contextlib.redirect_stderr(err),
        ):
            solid = {"meshes/f/furn_painting_01.gmd": ((0.0, 0.0, 0.0), (9.0, 1.0, 9.0))}
            models_for = guarconv._paint_canvas(writer, world, m, bounds, {}, solid, 512)
        ((key, copy),) = models_for.items()
        self.assertEqual(key, ("Seyda Neen, Arrille's Tradehouse", 7))
        self.assertNotEqual(copy, "meshes/f/furn_painting_01.gmd")
        self.assertIn(copy, writer.files)
        self.assertIn(copy, bounds)
        self.assertEqual(solid[copy], solid["meshes/f/furn_painting_01.gmd"])  # and as solid
        new_texture = gmd_texture_names(writer.files[copy])[0]
        self.assertNotEqual(new_texture.lower(), texture.lower())
        self.assertIn(new_texture.lower(), writer.files)
        self.assertEqual(writer.files["meshes/f/furn_painting_01.gmd"], gmd)  # the rest unchanged
        self.assertIn('coc "Seyda Neen, Arrille\'s Tradehouse"', err.getvalue())


class CellsTest(unittest.TestCase):
    def test_build_cells_draws_that_object_with_the_copy(self):
        import tempfile

        import cells
        from esm import ContentFile, Header, write_content_file
        from loadorder import merge
        from test_cells import interior_with_light, named, sub, zstring
        from test_cells import placed as placed_ref

        records = [
            named("STAT", "painting", sub("MODL", zstring("f\\furn_painting_01.nif"))),
            interior_with_light("Room", 0, 0, placed_ref(1, "painting"), placed_ref(2, "painting")),
        ]
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "Morrowind.esm"
            write_content_file(path, Header(), records)
            world = merge([ContentFile.load(path)])
        where = cells.placements_by_model(world)["meshes/f/furn_painting_01.gmd"]
        self.assertEqual([(w[0], w[1]) for w in where], [("Room", True), ("Room", True)])
        bounds = {
            "meshes/f/furn_painting_01.gmd": ((0.0, 0.0, 0.0), 10.0),
            "meshes/f/furn_painting_0c.gmd": ((0.0, 0.0, 0.0), 10.0),
        }
        models_for = {("Room", where[1][2]): "meshes/f/furn_painting_0c.gmd"}
        (room,) = cells.build_cells(world, bounds, None, None, models_for)
        self.assertEqual(len(room.models["meshes/f/furn_painting_01.gmd"]), 1)
        self.assertEqual(len(room.models["meshes/f/furn_painting_0c.gmd"]), 1)


if __name__ == "__main__":
    unittest.main()

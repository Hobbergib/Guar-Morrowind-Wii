"""Tests for canvas.py: which painting pack build gives its own canvas."""

import contextlib
import io
import os
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import canvas  # noqa: E402
import guarconv  # noqa: E402
from pack import PackError, PackWriter  # noqa: E402
from texture import convert, read_dds, read_gtx  # noqa: E402

FRAME = "textures/tx_wood_frame.gtx"


def models(**kw):
    return {f"meshes/f/{name}.gmd": textures for name, textures in kw.items()}


def placed(**kw):
    return {f"meshes/f/{name}.gmd": spots for name, spots in kw.items()}


class PickTest(unittest.TestCase):
    def test_the_canvas_of_a_painting_placed_once(self):
        m = models(
            furn_painting_01=[FRAME, "textures/tx_painting_ship.gtx"],
            furn_painting_02=[FRAME, "textures/tx_painting_hills.gtx"],
            furn_table=[FRAME],
        )
        p = placed(
            furn_painting_01=[("Balmora, Guild", True)],
            furn_painting_02=[("Vivec, Hall", True)] * 3,  # three places: not hidden
            furn_table=[("Balmora, Guild", True)],
        )
        self.assertEqual(
            canvas.pick(m, p),
            ("textures/tx_painting_ship.gtx", "meshes/f/furn_painting_01.gmd", "Balmora, Guild"),
        )

    def test_never_a_texture_another_model_uses(self):
        m = models(furn_painting_01=[FRAME], furn_table=[FRAME])
        p = placed(furn_painting_01=[("A", True)], furn_table=[("A", True)])
        self.assertIsNone(canvas.pick(m, p))

    def test_a_painting_before_a_tapestry_and_inside_before_outside(self):
        m = models(
            furn_de_tapestry_01=["textures/tx_tapestry_01.gtx"],
            ex_painting_sign=["textures/tx_sign.gtx"],
            furn_portrait_lord=["textures/tx_wood.gtx", "textures/tx_lord.gtx"],
        )
        p = placed(
            furn_de_tapestry_01=[("A", True)],
            ex_painting_sign=[("-2,-9", False)],
            furn_portrait_lord=[("B", True)],
        )
        texture, model, cell = canvas.pick(m, p)
        self.assertEqual((model, cell), ("meshes/f/furn_portrait_lord.gmd", "B"))
        # both its textures are its own, and neither is named for paint: by name
        self.assertEqual(texture, "textures/tx_lord.gtx")
        del m["meshes/f/furn_portrait_lord.gmd"]
        self.assertEqual(canvas.pick(m, p)[1], "meshes/f/ex_painting_sign.gmd")
        del m["meshes/f/ex_painting_sign.gmd"]
        self.assertEqual(canvas.pick(m, p)[1], "meshes/f/furn_de_tapestry_01.gmd")

    def test_a_texture_named_for_paint_before_others(self):
        m = models(furn_painting_03=["textures/tx_a_trim.gtx", "textures/tx_paint_03.gtx"])
        p = placed(furn_painting_03=[("A", True)])
        self.assertEqual(canvas.pick(m, p)[0], "textures/tx_paint_03.gtx")

    def test_unplaced_or_unnamed_models_are_left_alone(self):
        m = models(furn_painting_01=["textures/tx_p.gtx"], furn_chair=["textures/tx_c.gtx"])
        self.assertIsNone(canvas.pick(m, placed(furn_chair=[("A", True)])))


class CanvasTest(unittest.TestCase):
    def test_the_picture_converts_small(self):
        tex, _ = convert(read_dds(canvas.dds(), "canvas"), max_size=512)
        self.assertEqual((tex.format_name, tex.width, tex.height), ("CMPR", 128, 128))
        self.assertFalse(tex.has_alpha)

    def test_pack_build_replaces_only_that_texture(self):
        writer = PackWriter()
        writer.add("textures/tx_paint_01.gtx", b"old canvas")
        writer.add(FRAME, b"wood")
        cells = [
            SimpleNamespace(
                label="Seyda Neen, Arrille's Tradehouse",
                interior=True,
                models={"meshes/f/furn_painting_01.gmd": [object()]},
            )
        ]
        m = {"meshes/f/furn_painting_01.gmd": [FRAME, "textures/tx_paint_01.gtx"]}
        err = io.StringIO()
        with mock.patch.dict(os.environ, {"GUAR_CANVAS": ""}), contextlib.redirect_stderr(err):
            guarconv._paint_canvas(writer, m, cells, 512)
        self.assertEqual(err.getvalue(), "")  # says nothing unless asked
        gtx = writer.files["textures/tx_paint_01.gtx"]
        self.assertEqual(read_gtx(gtx).width, 128)
        self.assertEqual(writer.files[FRAME], b"wood")
        with mock.patch.dict(os.environ, {"GUAR_CANVAS": "1"}), contextlib.redirect_stderr(err):
            guarconv._paint_canvas(writer, m, cells, 512)
        self.assertIn("Arrille's Tradehouse", err.getvalue())

    def test_replace_needs_the_file_there(self):
        writer = PackWriter()
        with self.assertRaises(PackError):
            writer.replace("textures/nothing.gtx", b"")


if __name__ == "__main__":
    unittest.main()

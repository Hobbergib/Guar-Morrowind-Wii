"""Tests for the NPC check (npccheck.py): a dressed NPC with a piece far
from the bone it's tied to (the patched armor that floated before PR #65)
is flagged; one drawn right isn't."""

import os
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import attach  # noqa: E402
import npccheck  # noqa: E402
from mesh import build_model, read_gmd, write_gmd  # noqa: E402
from nif import read_nif  # noqa: E402
from pack import PackReader, PackWriter  # noqa: E402
from test_nif import (  # noqa: E402
    QUAD,
    av_object,
    f32,
    i32,
    links,
    nif,
    node,
    tri_shape_data,
    u32,
)
from test_npcs import skeleton, skinned_part  # noqa: E402
from test_skin import bone_node, skin_bone  # noqa: E402


def shifted_skinned_part(down):
    """A skinned piece tied to Bip01 Head whose skin moves it `down` below
    the bone: how the patch's armor came out while the shape's own
    transform was dropped."""
    skin_data = f32(1, 0, 0, 0, 1, 0, 0, 0, 1) + f32(0, 0, -down) + f32(1.0) + u32(1) + i32(-1)
    skin_data += skin_bone([(v, 1.0) for v in range(4)])
    return attach.part_file(
        read_nif(
            nif(
                [
                    ("NiNode", node("", children=[1, 3])),
                    ("NiNode", bone_node("Bip01", children=[2])),
                    ("NiNode", bone_node("Bip01 Head")),
                    ("NiTriShape", av_object("Tri Head 2") + i32(4) + i32(5)),
                    ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2)])),
                    ("NiSkinInstance", i32(6) + i32(1) + links(2)),
                    ("NiSkinData", skin_data),
                ]
            ),
            "shifted.nif",
        )
    )


def dressed(part):
    return write_gmd(build_model(attach.dress(skeleton(), None, [(part, "Head", "Head")])))


class ReachTest(unittest.TestCase):
    def test_a_piece_on_its_bone_is_fine(self):
        self.assertEqual(npccheck.check_model(read_gmd(dressed(skinned_part())), "ok.gmd"), [])

    def test_a_piece_far_from_its_bone_is_flagged(self):
        [problem] = npccheck.check_model(read_gmd(dressed(shifted_skinned_part(100))), "bad.gmd")
        self.assertEqual(problem.bone, "Bip01 Head")
        self.assertAlmostEqual(problem.distance, 100, delta=2)
        self.assertEqual(problem.limit, npccheck.reach_limit("Bip01 Head"))

    def test_a_little_way_off_is_within_reach(self):
        # helmets on Bip01 Head reach about 23 in the patch's own models
        helm = read_gmd(dressed(shifted_skinned_part(20)))
        self.assertEqual(npccheck.check_model(helm, "helm.gmd"), [])

    def test_reaches_by_bone(self):
        [reach] = npccheck.reaches(read_gmd(dressed(shifted_skinned_part(60))))
        self.assertEqual(reach.bone, "Bip01 Head")
        self.assertAlmostEqual(reach.distance, 60, delta=2)

    def test_limits(self):
        self.assertEqual(npccheck.reach_limit("BIP01 SPINE"), 80 * npccheck.SPARE)
        self.assertEqual(npccheck.reach_limit("Bip01 R Finger1"), 24 * npccheck.SPARE)
        self.assertEqual(npccheck.reach_limit("Tail"), npccheck.OTHER_REACH * npccheck.SPARE)


class PackTest(unittest.TestCase):
    def test_check_pack_reads_only_npc_models(self):
        with tempfile.TemporaryDirectory() as tmp:
            writer = PackWriter()
            writer.add("meshes/npcs/aaaa.gmd", dressed(skinned_part()))
            writer.add("meshes/npcs/bbbb.gmd", dressed(shifted_skinned_part(100)))
            writer.add("meshes/npcs/cccc.gmd", b"not a model")
            writer.add("meshes/x/barrel.gmd", b"not looked at")
            path = os.path.join(tmp, "guar.pak")
            writer.write(path)
            report = npccheck.check_pack(PackReader(path))
        self.assertEqual(report.models, 3)
        self.assertEqual([p.model for p in report.problems], ["meshes/npcs/bbbb.gmd"])
        self.assertEqual([name for name, _ in report.errors], ["meshes/npcs/cccc.gmd"])


class SheetTest(unittest.TestCase):
    def test_problems_come_first_with_names(self):
        good, bad = "meshes/npcs/aaaa.gmd", "meshes/npcs/bbbb.gmd"
        wearers = {
            good: [
                npccheck.Placed("fargoth", "Fargoth", "Seyda Neen (exterior -2, -9)", "coe -2 -9")
            ],
            bad: [npccheck.Placed("guard", "Guard <1>", "Hall (interior)", 'coc "Hall"')],
        }
        problems = {bad: [npccheck.Problem(bad, "Bip01 Head", "helm.dds", 100.0, 33.75)]}
        with tempfile.TemporaryDirectory() as tmp:
            [page] = npccheck.write_sheets(tmp, [good, bad], wearers, problems)
            text = Path(tmp, page).read_text(encoding="utf-8")
        self.assertEqual(page, "index.html")
        self.assertLess(text.index("Guard &lt;1&gt;"), text.index("Fargoth"))
        self.assertIn('class="bad"', text)
        self.assertIn("coe -2 -9", text)
        self.assertIn("helm.dds is 100 from Bip01 Head (at most 34)", text)
        self.assertIn('src="bbbb.png"', text)

    def test_pages(self):
        models = [f"meshes/npcs/{i:04}.gmd" for i in range(npccheck.PER_PAGE + 1)]
        with tempfile.TemporaryDirectory() as tmp:
            self.assertEqual(
                npccheck.write_sheets(tmp, models, {}, {}), ["index.html", "page2.html"]
            )


if __name__ == "__main__":
    unittest.main()

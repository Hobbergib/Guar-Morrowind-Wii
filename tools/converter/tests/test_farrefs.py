"""Tests for farrefs.py: the objects scripts name, for finding them outside
the active cells."""

import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import farrefs  # noqa: E402
from cells import name_hash  # noqa: E402
from esm import ContentFile, Header, write_content_file  # noqa: E402
from loadorder import merge  # noqa: E402
from test_cells import interior_with_light, named, placed, sub, zstring  # noqa: E402
from test_loadorder import exterior  # noqa: E402
from test_scripts import script  # noqa: E402

TEXT = """Begin FarScript
if ( "Far Box"->GetDisabled == 0 )
    "Far Box"->Disable
endif
far_npc->Enable
set x to GetDistance "far_rock"
player->GetPos x
End
"""


def world_of(records):
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "Morrowind.esm"
        write_content_file(path, Header(), records)
        return merge([ContentFile.load(path)])


class FarRefsTest(unittest.TestCase):
    def setUp(self):
        deleted = placed(9, "far_rock", (7.0, 8.0, 9.0))
        deleted.append(sub("DELE", b"\0\0\0\0"))
        self.world = world_of(
            [
                named("STAT", "far box", sub("MODL", zstring("f\\box.nif"))),
                named("STAT", "far_rock", sub("MODL", zstring("f\\rock.nif"))),
                named("STAT", "unnamed_thing", sub("MODL", zstring("f\\thing.nif"))),
                named("NPC_", "far_npc"),
                script("FarScript", TEXT),
                interior_with_light(
                    "Far Room",
                    0,
                    0,
                    placed(1, "Far Box", (10.0, 20.0, 30.0), rot=(0.0, 0.0, 1.5), scale=2.0),
                    placed(2, "unnamed_thing"),  # no script names it
                    placed(3, "far_npc", (1.0, 2.0, 3.0)),
                    deleted,  # deleted: not there
                ),
                exterior(4, -5, placed(4, "far_rock", (32800.0, -40000.0, 5.0))),
                exterior(6, 6, placed(5, "far box", (49200.0, 49200.0, 0.0))),
            ]
        )

    def test_the_objects_scripts_name(self):
        entries = farrefs.read_far_refs(farrefs.far_refs(self.world))
        ids = sorted(e["id"].lower() for e in entries)
        self.assertEqual(ids, ["far box", "far box", "far_npc", "far_rock"])
        hashes = [e["hash"] for e in entries]
        self.assertEqual(hashes, sorted(hashes))

    def test_where_each_is(self):
        entries = farrefs.read_far_refs(farrefs.far_refs(self.world))
        box = [e for e in entries if e["id"].lower() == "far box"]
        # the first in the load order first: the one in Far Room
        self.assertEqual(box[0]["cell"], "Far Room")
        self.assertEqual(box[0]["flags"], farrefs.FLAG_INTERIOR)
        self.assertEqual(box[0]["pos"], (10.0, 20.0, 30.0))
        self.assertAlmostEqual(box[0]["rot"][2], 1.5)
        self.assertEqual(box[0]["scale"], 2.0)
        self.assertEqual(box[0]["hash"], name_hash("FAR BOX"))
        self.assertEqual(box[1]["cell"], "6,6")
        (rock,) = [e for e in entries if e["id"] == "far_rock"]
        self.assertEqual((rock["cell"], rock["flags"]), ("4,-5", 0))  # outside
        (npc,) = [e for e in entries if e["id"] == "far_npc"]
        self.assertEqual(npc["flags"], farrefs.FLAG_ACTOR | farrefs.FLAG_INTERIOR)
        self.assertEqual(npc["ref"], (3, 0))

    def test_words(self):
        words = farrefs.script_words(self.world)
        self.assertIn("far box", words)  # between quotes, spaces and all
        self.assertIn("far_npc", words)  # far_npc->Enable
        self.assertIn("far_rock", words)
        self.assertNotIn("far_npc-", words)


if __name__ == "__main__":
    unittest.main()

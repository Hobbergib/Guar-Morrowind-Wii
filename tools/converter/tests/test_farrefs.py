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
from test_loadorder import dial, exterior, info  # noqa: E402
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

    def test_unquoted_variables(self):
        # set far_lever.pulled to 1: the object's ID ends at the dot
        world = world_of([script("Puller", "begin Puller\nset far_lever.pulled to 1\nend")])
        self.assertIn("far_lever", farrefs.script_words(world))

    def test_dialogue_results_name_objects_too(self):
        # OpenMW runs a response's result (INFO BNAM) as a script
        response = info("1")
        response.subrecords.append(sub("BNAM", b'"Dialogue Door"->Unlock'))
        world = world_of(
            [
                named("STAT", "dialogue door", sub("MODL", zstring("f\\door.nif"))),
                dial("some topic"),
                response,
                interior_with_light("Door Room", 0, 0, placed(1, "Dialogue Door")),
            ]
        )
        self.assertIn("dialogue door", farrefs.script_words(world))
        entries = farrefs.read_far_refs(farrefs.far_refs(world))
        self.assertEqual([e["id"] for e in entries], ["Dialogue Door"])

    def test_load_order_not_cell_order(self):
        # the same ID twice in one file: the lower number first, though its
        # cell comes later
        world = world_of(
            [
                named("STAT", "far box", sub("MODL", zstring("f\\box.nif"))),
                script("FarScript", TEXT),
                interior_with_light("Far Room", 0, 0, placed(7, "far box")),
                exterior(1, 1, placed(2, "far box", (8200.0, 8200.0, 0.0))),
            ]
        )
        entries = farrefs.read_far_refs(farrefs.far_refs(world))
        self.assertEqual(
            [(e["cell"], e["ref"]) for e in entries], [("1,1", (2, 0)), ("Far Room", (7, 0))]
        )


if __name__ == "__main__":
    unittest.main()

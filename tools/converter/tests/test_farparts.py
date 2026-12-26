"""Tests for farparts.py: whom scripts send somewhere, with their part of
their own cell's file."""

import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import cells  # noqa: E402
import farparts  # noqa: E402
import npcs  # noqa: E402
from esm import zstring  # noqa: E402
from test_actors import Files, boxed, world  # noqa: E402
from test_cells import interior_with_light, light, named, placed, sub  # noqa: E402
from test_loadorder import dial, exterior, info  # noqa: E402
from test_npcs import SKIN, npc, race  # noqa: E402
from test_scripts import script  # noqa: E402

SENDS = """begin Sends
short Position
if ( Position == 0 )
    "Far One"->PositionCell 1 2 3 90 "Else Where"
    far_two -> Position, 1, 2, 3, 0
    player->PositionCell 1 2 3 90 "Else Where"
    "named_only"->Disable
    "far three".positioncell 1 2 3 90 "Else Where"
endif
end
"""


def result(text):
    response = info("1")
    response.subrecords.append(sub("BNAM", text))
    return response


class SentTest(unittest.TestCase):
    def test_whom_scripts_send(self):
        w = world(script("Sends", SENDS), dial("topic"), result(b'"Far Four"->Position 1 2 3 4'))
        self.assertEqual(farparts.sent(w), {"far one", "far_two", "far three", "far four"})

    def test_nobody(self):
        parts, count, too_long = farparts.far_parts(world(), [])
        self.assertEqual((count, too_long), (0, []))
        self.assertEqual(farparts.read_far_parts(parts), [])


class PartsTest(unittest.TestCase):
    def setUp(self):
        wander = sub("AI_W", struct.pack("<hhB", 128, 5, 0) + bytes([60] * 8) + b"\1")
        self.world = world(
            race("Dark Elf"),
            *SKIN,
            script("Sends", SENDS),
            script("Hers", "begin Hers\nend"),
            light("lamp", 500, (255, 255, 255, 0)),
            npc("far one", extra=[wander, sub("SCRI", zstring("Hers"))]),
            npc("far_two"),
            npc("named_only"),
            interior_with_light(
                "Far Room",
                0,
                0,
                placed(5, "lamp", (10.0, 0.0, 0.0)),
                placed(6, "named_only"),
                placed(7, "Far One", (100.0, 200.0, 300.0), rot=(0.0, 0.0, 1.5), scale=2.0),
            ),
            exterior(-3, 4, placed(2, "far_two", (-20000.0, 40000.0, 5.0))),
        )
        people = npcs.Npcs(
            self.world, Files({"meshes\\base_anim.nif": boxed((30, 30, 60), (0, 0, 60))})
        )
        self.model = people.by_id["far one"].look.pack_name()
        self.cells = cells.build_cells(
            self.world, {self.model: ((0.0, 0.0, 0.0), 10.0)}, npcs=people
        )

    def test_where_they_are(self):
        data, count, too_long = farparts.far_parts(self.world, self.cells)
        self.assertEqual((count, too_long), (2, []))
        two, one = farparts.read_far_parts(data)  # by reference
        self.assertEqual((two["ref"], two["inside"], two["at"]), ((0, 2), False, (-3, 4)))
        self.assertEqual((one["ref"], one["inside"], one["cell"]), ((0, 7), True, "Far Room"))

    def test_their_part_of_their_cell(self):
        data, _count, _too_long = farparts.far_parts(self.world, self.cells)
        part = cells.read_gcl(farparts.read_far_parts(data)[1]["part"])
        [room] = [c for c in self.cells if c.label == "Far Room"]
        whole = cells.read_gcl(room.data)
        k = whole["ids"].index(part["ids"][0])
        self.assertEqual(part["ids"], [(7, 0, whole["ids"][k][2])])
        self.assertEqual(part["models"], [(self.model, 0, 1)])
        self.assertEqual(part["names"], [whole["names"][k]])
        [her] = part["actors"]
        [there] = [a for a in whole["actors"] if a["ref"] == k]
        self.assertEqual(her, dict(there, ref=0))
        self.assertEqual(len(her["packages"]), 1)
        [scripted] = part["scripted"]
        self.assertEqual(scripted, dict(whole["scripted"][0], ref=0))
        self.assertEqual((scripted["script"], scripted["pos"]), ("Hers", (100.0, 200.0, 300.0)))
        # Placed the same, but with no light of the room's: she's lit where she is.
        same = slice(0, 15)
        self.assertEqual(part["refs"][0][same], whole["refs"][k][same])
        self.assertEqual(part["lights"], [])
        self.assertNotEqual(whole["lights"], [])
        self.assertTrue(all(slot == cells.NO_LIGHT for slot in part["refs"][0][-8:]))
        self.assertIsNone(part["water"])

    def test_one_too_long_is_said(self):
        room, before = self.cells[0], farparts.AWAY_FILE
        farparts.AWAY_FILE = 100
        try:
            data, count, too_long = farparts.far_parts(self.world, [room])
        finally:
            farparts.AWAY_FILE = before
        self.assertEqual((count, len(too_long)), (0, 1))
        self.assertEqual(farparts.read_far_parts(data), [])


if __name__ == "__main__":
    unittest.main()

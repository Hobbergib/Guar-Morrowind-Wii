"""greetings.py: who always has a Hello line, by OpenMW's dialogue filter."""

import struct
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from esm import Record, zstring  # noqa: E402
from greetings import Hellos, hello  # noqa: E402
from test_loadorder import named, sub  # noqa: E402


def line(*, disposition=0, rank=-1, sex=-1, player_rank=-1, asks=(), **texts):
    """A response; asks: (rule, value) of each condition; texts: by tag."""
    subs = [sub("INAM", zstring("1"))]
    subs.append(sub("DATA", struct.pack("<iibbbb", 1, disposition, rank, sex, player_rank, 0)))
    subs += [sub(tag, zstring(text)) for tag, text in texts.items()]
    for rule, value in asks:
        subs += [sub("SCVR", rule.encode()), sub("INTV", struct.pack("<i", value))]
    return Record("INFO", 0, subs)


def world(*lines):
    infos = [SimpleNamespace(record=rec) for rec in lines]
    return SimpleNamespace(dialogues={"hello": SimpleNamespace(infos=infos)})


def npc(race="Orc", cls="Smith", faction="", rank=0, female=False, name="someone", setting=30):
    stats = struct.pack("<hBBBxxxi", 1, 50, 0, rank, 0)
    subs = [sub("RNAM", zstring(race)), sub("CNAM", zstring(cls)), sub("ANAM", zstring(faction))]
    subs += [sub("NPDT", stats), sub("FLAG", struct.pack("<I", female))]
    return named("NPC_", name, *subs, sub("AIDT", struct.pack("<HBBBxxxi", setting, 0, 0, 0, 0)))


LOW, HIGH = ("02sX5Random100", 49), ("02sX3Random100", 50)  # <= 49, >= 50


class HelloTest(unittest.TestCase):
    def always(self, who, *lines):
        return Hellos(world(*lines)).always(who)

    def test_the_setting(self):
        self.assertEqual(hello(npc(setting=60)), 60)
        self.assertEqual(hello(named("NPC_", "bare")), 0)

    def test_nobody_without_a_line(self):
        self.assertFalse(Hellos(SimpleNamespace(dialogues={})).always(npc()))
        self.assertFalse(self.always(npc(), line(RNAM="Breton")))
        self.assertTrue(self.always(npc(), line(RNAM="orc")))  # whatever the case
        self.assertTrue(self.always(npc(), line()))

    def test_every_chance_has_to_have_one(self):
        self.assertFalse(self.always(npc(), line(asks=[LOW])))
        self.assertTrue(self.always(npc(), line(asks=[LOW]), line(RNAM="Orc", asks=[HIGH])))
        self.assertFalse(self.always(npc(), line(asks=[LOW]), line(RNAM="Breton", asks=[HIGH])))
        self.assertFalse(self.always(npc(), line(asks=[LOW, HIGH])))  # never
        self.assertFalse(self.always(npc(), line(asks=[("02sX4Random100", 100)])))  # < 100

    def test_what_isnt_the_actors_own_doesnt_count(self):
        for other in (
            line(disposition=30),
            line(player_rank=0),
            line(DNAM="Mages Guild"),
            line(ANAM="Balmora"),
            line(asks=[("01430", 1)]),
            line(asks=[("02sX0PCRace", 2)]),
            line(asks=[("04JX3BM_Trial", 10)]),
        ):
            self.assertFalse(self.always(npc(), other))
            self.assertTrue(self.always(npc(), other, line()))

    def test_sex_class_faction_and_rank(self):
        woman, man = npc(female=True), npc()
        self.assertTrue(self.always(woman, line(sex=1)) and self.always(man, line(sex=0)))
        self.assertFalse(self.always(woman, line(sex=0)) or self.always(man, line(sex=1)))
        unsaid = named("NPC_", "someone", sub("RNAM", zstring("Orc")), sub("FLAG", b""))
        self.assertTrue(self.always(unsaid, line(sex=0)))  # as npcs.py takes them
        self.assertTrue(self.always(man, line(CNAM="Smith")))
        self.assertFalse(self.always(man, line(CNAM="Guard")))
        mage = npc(faction="Mages Guild", rank=3)
        self.assertTrue(self.always(mage, line(FNAM="Mages Guild", rank=3)))
        self.assertFalse(self.always(mage, line(FNAM="Mages Guild", rank=4)))
        self.assertTrue(self.always(mage, line(rank=2)))
        self.assertFalse(self.always(man, line(rank=0)))  # of no faction, so no rank
        self.assertTrue(self.always(man, line(FNAM="FFFF")))
        self.assertFalse(self.always(mage, line(FNAM="FFFF")))

    def test_lines_of_ones_own(self):
        self.assertTrue(self.always(npc(name="Fargoth"), line(ONAM="fargoth")))
        self.assertFalse(self.always(npc(), line(ONAM="fargoth")))
        # Another of the same race, class and so on isn't taken for them.
        hellos = Hellos(world(line(ONAM="fargoth")))
        self.assertFalse(hellos.always(npc()))
        self.assertTrue(hellos.always(npc(name="Fargoth")))
        self.assertFalse(hellos.always(npc()))

    def test_a_creature_only_has_its_own(self):
        rat = named("CREA", "rat")
        self.assertFalse(self.always(rat, line()))
        self.assertTrue(self.always(rat, line(ONAM="rat", RNAM="Orc", sex=1)))


if __name__ == "__main__":
    unittest.main()

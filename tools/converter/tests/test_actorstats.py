"""Tests for actors' speeds and AI packages (actorstats.py) and path grids
(pathgrids.py), against OpenMW's formulas (npc.cpp, creature.cpp,
autoCalculateAttributes) and its AIPackageList and Pathgrid."""

import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import actors  # noqa: E402
import actorstats as A  # noqa: E402
import cells  # noqa: E402
import npcs  # noqa: E402
import pathgrids  # noqa: E402
from esm import zstring  # noqa: E402
from test_actors import Files, boxed, creature, world  # noqa: E402
from test_cells import interior_with_light, placed  # noqa: E402
from test_loadorder import named, sub  # noqa: E402
from test_npcs import SKIN, npc, race  # noqa: E402


def misc(name, weight):
    return named("MISC", name, sub("MCDT", struct.pack("<fii", weight, 1, 0)))


def carries(name, count):
    return sub("NPCO", struct.pack("<i", count) + name.encode().ljust(32, b"\0"))


def npdt(speed=40, strength=50, athletics=0, level=1, acrobatics=0):
    """A record's own stats (52 bytes): attributes, then skills."""
    attributes = [50] * 8
    attributes[A.STRENGTH], attributes[A.SPEED] = strength, speed
    skills = [0] * 27
    skills[A.SKILL_ATHLETICS], skills[A.SKILL_ACROBATICS] = athletics, acrobatics
    data = struct.pack("<h", level) + bytes(attributes) + bytes(skills) + bytes(1)
    return data + struct.pack("<3H", 100, 100, 100) + bytes(6)


def person(name, *subs, stats=None):
    base = [
        sub("RNAM", zstring("Dark Elf")),
        sub("CNAM", zstring("Guard")),
        sub("NPDT", stats if stats is not None else npdt()),
        sub("FLAG", struct.pack("<I", 0)),
    ]
    return named("NPC_", name, *base, *subs)


def beast(name, speed=50, strength=50, combat=0, flags=0x48, *subs):
    stats = [0] * 24
    stats[2 + A.STRENGTH], stats[2 + A.SPEED], stats[14], stats[10] = strength, speed, combat, 10
    return named(
        "CREA",
        name,
        sub("MODL", zstring("r\\rat.nif")),
        sub("NPDT", struct.pack("<24i", *stats)),
        sub("FLAG", struct.pack("<I", flags)),
        *subs,
    )


def stats_of(w, kind, name):
    find = A.npc_stats if kind == "NPC_" else A.creature_stats
    return find(w, A.settings(w), w.get(kind, name), name)


class SpeedTest(unittest.TestCase):
    def test_an_npcs_walk_and_run(self):
        w = world(person("fast", stats=npdt(speed=60, athletics=30)))
        s = stats_of(w, "NPC_", "fast")
        self.assertAlmostEqual(s.walk, 100 + 0.6 * 100)
        self.assertAlmostEqual(s.run, 160 * (0.3 * 1.0 + 1.75))
        self.assertAlmostEqual(s.swim, 160 * (0.5 + 0.3 * 0.1), places=5)
        self.assertEqual(s.fly, 0.0)
        self.assertEqual(s.flags, A.WALKS | A.SWIMS | A.BIPEDAL)

    def test_what_it_carries_slows_it(self):
        w = world(misc("anvil", 25.0), person("smith", carries("anvil", 5)))
        # 125 of 250 (Strength 50 x 5): half of fEncumberedMoveEffect's 0.3 off
        self.assertAlmostEqual(stats_of(w, "NPC_", "smith").walk, 140 * 0.85, places=4)

    def test_restocked_goods_count_by_their_size(self):
        w = world(misc("anvil", 25.0), person("smith", carries("anvil", -5)))
        self.assertAlmostEqual(stats_of(w, "NPC_", "smith").walk, 140 * 0.85, places=4)

    def test_too_much_and_it_doesnt_move(self):
        w = world(misc("anvil", 25.0), person("smith", carries("anvil", 11)))
        s = stats_of(w, "NPC_", "smith")
        self.assertEqual((s.walk, s.run, s.swim), (0.0, 0.0, 0.0))

    def test_the_games_settings_count(self):
        gmst = named("GMST", "fMaxWalkSpeed", sub("FLTV", struct.pack("<f", 300.0)))
        w = world(gmst, person("fast", stats=npdt(speed=50)))
        self.assertAlmostEqual(stats_of(w, "NPC_", "fast").walk, 200.0)

    def test_a_creature_runs_at_its_walk(self):
        s = stats_of(world(beast("rat", speed=8, combat=20)), "CREA", "rat")
        self.assertAlmostEqual(s.walk, 5 + 0.08 * 295)
        self.assertEqual(s.run, s.walk)
        self.assertAlmostEqual(s.swim, s.walk * (0.5 + 0.2 * 0.1), places=5)
        self.assertEqual((s.fly, s.flags), (0.0, 0x48))

    def test_in_the_air_it_keeps_part_of_its_speed(self):
        w = world(
            person("guard", stats=npdt(acrobatics=20)),
            person("acrobat", stats=npdt(acrobatics=100)),
        )
        self.assertAlmostEqual(stats_of(w, "NPC_", "guard").fall, 0.6)  # 0.5 + 0.5 x 20 / 100
        self.assertEqual(stats_of(w, "NPC_", "acrobat").fall, 1.0)
        # a creature's Acrobatics is its Stealth (Creature::getSkill)
        stats = [0] * 24
        stats[14], stats[15], stats[16] = 90, 80, 30
        w = world(named("CREA", "rat", sub("NPDT", struct.pack("<24i", *stats))))
        self.assertAlmostEqual(stats_of(w, "CREA", "rat").fall, 0.65)

    def test_one_that_flies(self):
        s = stats_of(world(beast("racer", speed=100, flags=0x28)), "CREA", "racer")
        self.assertAlmostEqual(s.fly, 300.0)


class AttributeTest(unittest.TestCase):
    def test_autocalculated_from_race_class_and_level(self):
        # RADT: seven skill bonuses, then each attribute for men and women
        radt = struct.pack("<14i", *([-1, 0] * 7))
        for a in range(8):
            radt += struct.pack("<2i", 40 + a, 30 + a)
        radt += struct.pack("<4fi", 1, 1, 1, 1, 0)
        # CLDT: attributes Speed and Luck, combat, minor skills 0-4, major 5-9
        skills = [x for k in range(5) for x in (k, 5 + k)]
        cldt = struct.pack("<3i10i", A.SPEED, 7, 0, *skills) + bytes(12)
        stats = struct.pack("<h", 11) + bytes(10)  # level 11, the rest worked out
        w = world(
            named("RACE", "Dark Elf", sub("RADT", radt)),
            named("CLAS", "Guard", sub("CLDT", cldt[:60])),
            person("auto", stats=stats),
        )
        got = A.npc_attributes(w, w.get("NPC_", "auto"))
        # Speed's skills: 8 (major: 1), 17, 22, 23, 26 (0.2 each): 1.8 a level
        self.assertEqual(got[A.SPEED], 40 + 4 + 10 + 18)
        # Strength's: 1 (minor: 0.5), 4 (0.5), 5, 6 (1 each), 20 (0.2): 3.2
        self.assertEqual(got[A.STRENGTH], 40 + 32)

    def test_a_records_own(self):
        w = world(person("own", stats=npdt(speed=77, strength=66)))
        got = A.npc_attributes(w, w.get("NPC_", "own"))
        self.assertEqual((got[A.SPEED], got[A.STRENGTH]), (77, 66))


class PackageTest(unittest.TestCase):
    def test_every_kind_in_order(self):
        idles = bytes([60, 20, 10, 0, 0, 0, 0, 5])
        w = world(
            person(
                "busy",
                sub("AI_W", struct.pack("<hhB", 512, 5, 8) + idles + b"\1"),
                sub("AI_T", struct.pack("<3fB", 1, 2, 3, 0) + bytes(3)),
                sub("AI_F", struct.pack("<3fh", 4, 5, 6, 7) + b"player".ljust(32, b"\0") + b"\1\0"),
                sub("CNDT", zstring("Some Cave")),
                sub("AI_A", b"lever".ljust(32, b"\0") + b"\1"),
            )
        )
        got = stats_of(w, "NPC_", "busy").packages
        self.assertEqual([p.kind for p in got], [A.WANDER, A.TRAVEL, A.FOLLOW, A.ACTIVATE])
        wander, travel, follow, use = got
        self.assertEqual((wander.distance, wander.duration, wander.time), (512, 5, 8))
        self.assertEqual((wander.idles, wander.repeats), (tuple(idles), True))
        self.assertEqual((travel.position, travel.repeats), ((1, 2, 3), False))
        self.assertEqual((follow.target, follow.cell, follow.duration), ("player", "Some Cave", 7))
        self.assertEqual((use.target, use.repeats), ("lever", True))


def grid(cell, points, links):
    """An interior's PGRD: points as (x, y, z), links as each point's list."""
    pgrp = b"".join(struct.pack("<3iBBxx", *p, 0, len(link)) for p, link in zip(points, links))
    pgrc = b"".join(struct.pack("<I", t) for link in links for t in link)
    data = struct.pack("<2iHH", 0, 0, 1024, len(points))
    return named("PGRD", cell, sub("DATA", data), sub("PGRP", pgrp), sub("PGRC", pgrc))


class PathGridTest(unittest.TestCase):
    def test_connected_parts(self):
        # 0-1-2 both ways; 3-4 both ways; 5 leads to 0 but nothing leads back
        links = [[1], [0, 2], [1], [4], [3], [0], []]
        parts = pathgrids.connected_parts(links)
        self.assertEqual(parts[0], parts[1])
        self.assertEqual(parts[1], parts[2])
        self.assertEqual(parts[3], parts[4])
        self.assertEqual(len({parts[0], parts[3], parts[5], parts[6]}), 4)

    def test_a_long_path_is_one_part(self):
        n = 5000
        links = [[k for k in (i - 1, i + 1) if 0 <= k < n] for i in range(n)]
        self.assertEqual(set(pathgrids.connected_parts(links)), {0})

    def test_a_ring_one_way_round_is_one_part(self):
        self.assertEqual(pathgrids.connected_parts([[1], [2], [0]]), [0, 0, 0])

    def test_round_trip(self):
        g = pathgrids.PathGrid([(1, -2, 3), (4000, 5, -60000)], [[1], [0]], [0, 0])
        data = b"head" + pathgrids.pack_grid(g)
        self.assertEqual(pathgrids.unpack_grid(data, 4), g)


class CellTest(unittest.TestCase):
    def test_what_a_cell_file_has_of_its_people(self):
        wander = sub("AI_W", struct.pack("<hhB", 128, 5, 0) + bytes([60] * 8) + b"\1")
        w = world(
            race("Dark Elf", weight=(0.8, 1.0)),
            *SKIN,
            npc("one", extra=[wander, sub("AIDT", struct.pack("<H10x", 30))]),
            npc("two", extra=[wander]),
            npc("still"),
            grid("Room", [(0, 0, 0), (200, 0, -5), (900, 0, 0)], [[1], [0], []]),
            interior_with_light(
                "Room",
                0,
                0,
                placed(1, "one", scale=2.0),
                placed(2, "two"),
                placed(3, "still"),
            ),
        )
        people = npcs.Npcs(w, Files({"meshes\\base_anim.nif": boxed((30, 30, 60), (0, 0, 60))}))
        name = people.by_id["one"].look.pack_name()
        [room] = cells.build_cells(w, {name: ((0.0, 0.0, 0.0), 10.0)}, npcs=people)
        back = cells.read_gcl(room.data)
        one, two, still = back["actors"]
        self.assertEqual(one["packages"], two["packages"])
        [package] = one["packages"]
        self.assertEqual((package.kind, package.distance, package.repeats), (A.WANDER, 128, True))
        self.assertEqual(still["packages"], [])
        # Its Hello setting; nobody has anything to say in this world.
        self.assertEqual((one["hello"], two["hello"]), (30, 0))
        self.assertFalse(one["flags"] & cells.ACTOR_SPEAKS)
        self.assertAlmostEqual(one["stride"], 1.6, places=5)
        self.assertAlmostEqual(one["speeds"][0], people.stats["one"].walk, places=3)
        self.assertAlmostEqual(one["fall"], people.stats["one"].fall, places=5)
        self.assertEqual(back["grid"].points, [(0, 0, 0), (200, 0, -5), (900, 0, 0)])
        self.assertEqual(back["grid"].links, [[1], [0], []])
        self.assertEqual(back["grid"].parts[0], back["grid"].parts[1])
        self.assertNotEqual(back["grid"].parts[0], back["grid"].parts[2])
        self.assertIsNone(back["water"])


class CreatureTest(unittest.TestCase):
    def test_a_creatures_flags_reach_the_cell(self):
        w = world(creature("racer", "r\\racer.nif", flags=0x28))
        c = actors.Creatures(w, Files({}))
        self.assertEqual(c.stats["racer"].flags, 0x28)


if __name__ == "__main__":
    unittest.main()

"""Tests for creatures (actors.py, anim.py's .kf side, and the cells that
place them), checked against OpenMW's Animation::reset and handleTextKey,
and correctActorModelPath and CreatureAnimation."""

import math
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import actors  # noqa: E402
import anim  # noqa: E402
import cells  # noqa: E402
from esm import (  # noqa: E402
    FLAG_PERSISTENT,
    ContentFile,
    Header,
    write_content_file,
    zstring,
)
from loadorder import merge  # noqa: E402
from nif import read_nif  # noqa: E402
from test_anim import keyframes, node_with  # noqa: E402
from test_cells import interior_with_light, placed  # noqa: E402
from test_firstperson import kf_nif  # noqa: E402
from test_loadorder import named, sub  # noqa: E402
from test_nif import IDENTITY, QUAD, f32, nif, node, shape, tri_shape_data, u32  # noqa: E402

# A creature's .kf, as the game's are: a Walk group, then an Idle that
# loops between its loop keys.
KEYS = [
    (0.0, "walk: start"),
    (1.0, "walk: stop"),
    (2.0, "idle: start"),
    (2.5, "idle: loop start"),
    (4.0, "idle: loop stop"),
    (4.5, "idle: stop"),
]


def beast(root="Beast"):
    """Root (0) > Bip01 (1) > Bone Low (2) > a quad (3, 4): a creature
    whose parts hang on its bones."""
    return nif(
        [
            ("NiNode", node_with(root, [1])),
            ("NiNode", node_with("Bip01", [2], translation=(0, 0, 50))),
            ("NiNode", node_with("Bone Low", [3], translation=(0, 0, -20))),
            ("NiTriShape", shape("Body", 4)),
            ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2), (0, 2, 3)])),
        ]
    )


# Bip01 slides along x (and rises) through the idle; Bone Low turns about z.
ROOT_KEYS = [(0.0, 0, 0, 0), (1.0, 300, 0, 0), (2.0, 0, 0, 0), (3.0, 40, 0, 20), (4.5, 0, 0, 0)]


def turn_z(degrees):
    half = math.radians(degrees) / 2
    return (math.cos(half), 0.0, 0.0, math.sin(half))


TURN_KEYS = [(t,) + turn_z(a) for t, a in ((0, 0), (1, 0), (2.5, 90), (4, 0))]


def beast_kf(keys=KEYS, root_name="Bip01"):
    return kf_nif(
        [(t, s.title()) for t, s in keys],
        [
            (root_name, keyframes(translations=(1, ROOT_KEYS))),
            ("Bone Low", keyframes(rotations=(1, TURN_KEYS))),
        ],
        stop=4.5,
    )


class GroupTimesTest(unittest.TestCase):
    def test_a_group_and_its_loop(self):
        self.assertEqual(anim.group_times(KEYS, "idle"), anim.Group(2.0, 4.5, 2.5, 4.0))

    def test_without_loop_keys_it_loops_start_to_stop(self):
        self.assertEqual(anim.group_times(KEYS, "walk"), anim.Group(0.0, 1.0, 0.0, 1.0))

    def test_other_groups_named_alike_dont_count(self):
        keys = [(0.0, "idle2: start"), (1.0, "idle2: stop"), (2.0, "idle: start")]
        self.assertIsNone(anim.group_times(keys, "idle"))  # no "idle: stop"
        self.assertEqual(anim.group_times(keys, "idle2"), anim.Group(0.0, 1.0, 0.0, 1.0))

    def test_garbage_after_stop_is_ignored(self):
        # the Scrib's "Idle3: Stop."
        keys = [(0.0, "idle3: start"), (1.0, "idle3: stop.")]
        self.assertEqual(anim.group_times(keys, "idle3"), anim.Group(0.0, 1.0, 0.0, 1.0))

    def test_no_group_or_a_stop_before_the_start(self):
        self.assertIsNone(anim.group_times(KEYS, "jump"))
        self.assertIsNone(anim.group_times([(1.0, "idle: start"), (0.5, "idle: stop")], "idle"))

    def test_the_last_keys_of_a_group_count(self):
        # undeadwolf_2.nif has two of a group's keys; the last ones are used
        keys = [
            (0.0, "idle: start"),
            (1.0, "idle: stop"),
            (5.0, "idle: start"),
            (6.0, "idle: stop"),
        ]
        self.assertEqual(anim.group_times(keys, "idle"), anim.Group(5.0, 6.0, 5.0, 6.0))

    def test_the_first_loop_stop_ends_the_loop(self):
        keys = KEYS + [(4.2, "idle: loop stop")]
        keys.sort(key=lambda k: k[0])
        self.assertEqual(anim.group_times(keys, "idle").loop_stop, 4.0)

    def test_loop_keys_past_the_loop_stop_are_never_met(self):
        keys = [(0.0, "idle: start"), (1.0, "idle: loop stop"), (1.5, "idle: loop start")]
        keys.append((2.0, "idle: stop"))
        self.assertEqual(anim.group_times(keys, "idle"), anim.Group(0.0, 2.0, 0.0, 1.0))


class ReadKfTest(unittest.TestCase):
    def test_text_keys_and_controllers(self):
        keys = [(1.0, "Idle: Stop"), (0.0, " Idle: Start\r\nWalk: Start ")]
        kf = anim.read_kf(read_nif(kf_nif(keys, [("Bip01", keyframes()), ("BIP01", keyframes())])))
        self.assertEqual(
            kf.text_keys, [(0.0, "idle: start"), (0.0, "walk: start"), (1.0, "idle: stop")]
        )
        self.assertEqual(list(kf.controllers), ["bip01"])  # the first of a name is kept

    def test_without_text_keys_or_controllers_there_is_none(self):
        self.assertIsNone(anim.read_kf(read_nif(kf_nif([], [("Bip01", keyframes())]))))
        self.assertIsNone(anim.read_kf(read_nif(kf_nif([(0.0, "Idle: Start")], []))))


class Files:
    """A VFS: files by name (any case), their bytes (b"" if only their
    being there matters)."""

    def __init__(self, files):
        self.files = {k.lower(): v for k, v in files.items()}

    def __contains__(self, name):
        return name.lower() in self.files

    def read(self, name):
        return self.files[name.lower()]


def box_bounds(extents, center=(0.0, 0.0, 0.0)):
    return u32(1) + f32(*center) + f32(*IDENTITY) + f32(*extents)


def boxed(extents, center):
    """A creature model whose only node besides its root is a "Bounding
    Box" with these bounds."""
    return nif(
        [
            ("NiNode", node("Creature", children=[1])),
            ("NiNode", node("Bounding Box", bounds=box_bounds(extents, center))),
        ]
    )


def world(*records):
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "Morrowind.esm"
        write_content_file(path, Header(), list(records))
        return merge([ContentFile.load(path)])


def creature(name, model, flags=8, scale=None, health=None, persistent=False):
    subs = [sub("MODL", zstring(model)), sub("FLAG", struct.pack("<I", flags))]
    if scale is not None:
        subs.append(sub("XSCL", struct.pack("<f", scale)))
    if health is not None:
        subs.append(sub("NPDT", bytes(40) + struct.pack("<i", health) + bytes(52)))
    return named("CREA", name, *subs, flags=FLAG_PERSISTENT if persistent else 0)


DEATH_KEYS = KEYS + [(5.0, "death1: start"), (6.0, "death1: stop")]
DEATH_KEYS += [(7.0, "swimdeath: start"), (8.0, "swimdeath: stop")]


class CreatureModelTest(unittest.TestCase):
    def test_the_x_model_when_its_kf_exists(self):
        vfs = Files({"meshes\\r\\xguar.kf": b""})
        self.assertEqual(
            actors.corrected_model("meshes\\r\\guar.nif", vfs), ("meshes\\r\\xguar.nif", True)
        )
        self.assertEqual(
            actors.corrected_model("meshes\\r\\rat.nif", vfs), ("meshes\\r\\rat.nif", False)
        )

    def test_animation_sources_in_openmws_order(self):
        w = world(
            creature("guar", "r\\Guar.nif"),
            creature("skeleton", "r\\Skeleton.nif", flags=9, scale=1.5),  # bipedal
            creature("liche", "r\\liche.nif", flags=9),
            creature("rock", "r\\rock.nif"),
            creature("dead guar", "r\\guar.nif", health=0),
        )
        vfs = Files(
            {
                "meshes\\r\\xguar.kf": b"",
                "meshes\\r\\xskeleton.kf": b"",
                "meshes\\xbase_anim.kf": b"",
            }
        )
        c = actors.Creatures(w, vfs)
        self.assertEqual(c.by_id["guar"].model, "meshes\\r\\xguar.nif")
        self.assertEqual(c.by_id["guar"].plain, "meshes\\r\\guar.nif")
        self.assertEqual(c.by_id["skeleton"].scale, 1.5)
        self.assertEqual(c.by_id["rock"].model, "meshes\\r\\rock.nif")
        self.assertEqual(c.by_id["guar"].sources, ["meshes\\r\\xguar.kf"])
        self.assertEqual(
            c.by_id["skeleton"].sources, ["meshes\\xbase_anim.kf", "meshes\\r\\xskeleton.kf"]
        )
        self.assertEqual(c.by_id["liche"].sources, ["meshes\\xbase_anim.kf"])
        self.assertEqual(c.by_id["rock"].sources, [])
        self.assertTrue(c.by_id["dead guar"].dead)
        self.assertFalse(c.by_id["guar"].dead)
        self.assertEqual(c.pack_name("guar"), "meshes/r/xguar.gmd")
        self.assertEqual(c.pack_name("dead guar"), "meshes/r/xguar.gmd")  # the same model
        self.assertEqual(
            c.sources()["meshes\\r\\xskeleton.nif"],
            ["meshes\\xbase_anim.kf", "meshes\\r\\xskeleton.kf"],
        )
        self.assertNotIn("meshes\\r\\rock.nif", c.sources())  # nothing animates it


class BoxTest(unittest.TestCase):
    def test_the_drawn_models_bounding_box(self):
        vfs = Files({"meshes\\r\\xguar.nif": boxed((40, 20, 30), (0, 10, 30))})
        (half, center) = actors.actor_shape(vfs, "meshes\\r\\xguar.nif", "meshes\\r\\guar.nif")
        self.assertEqual([round(v, 3) for v in half], [40, 20, 30])
        self.assertEqual([round(v, 3) for v in center], [0, 10, 30])

    def test_else_the_records_own_models(self):
        vfs = Files(
            {"meshes\\r\\xguar.nif": beast(), "meshes\\r\\guar.nif": boxed((5, 5, 9), (0, 0, 9))}
        )
        half, _center = actors.actor_shape(vfs, "meshes\\r\\xguar.nif", "meshes\\r\\guar.nif")
        self.assertEqual([round(v, 3) for v in half], [5, 5, 9])

    def test_else_round_its_collision_standing_on_its_origin(self):
        # the record's own model replaces the x model's shape, as addActor does
        vfs = Files(
            {"meshes\\r\\xguar.nif": boxed((0, 0, 0), (0, 0, 0)), "meshes\\r\\guar.nif": beast()}
        )
        half, center = actors.actor_shape(vfs, "meshes\\r\\xguar.nif", "meshes\\r\\guar.nif")
        xs = [v[0] for v in QUAD]
        self.assertAlmostEqual(half[0], (max(xs) - min(xs)) / 2)
        self.assertEqual(center, (0.0, 0.0, half[2]))

    def test_none(self):
        vfs = Files({"meshes\\r\\rock.nif": boxed((0, 0, 0), (0, 0, 0))})
        self.assertIsNone(actors.actor_shape(vfs, "meshes\\r\\rock.nif", "meshes\\r\\rock.nif"))

    def test_placed_square_and_centered_never_turns(self):
        m = cells.place((0, 0, 0), (0, 0, math.radians(30)), 2.0, True, (0, 0, 0), 1).matrix
        half, offset, turns = cells.actor_box_placed(((10, 10, 30), (0, 0, 30)), m)
        self.assertEqual([round(v, 4) for v in half], [20, 20, 60])
        self.assertEqual([round(v, 4) for v in offset], [0, 0, 60])
        self.assertFalse(turns)

    def test_placed_long_or_off_center_turns_on_the_wii(self):
        """Scaled, but as the model has it: the creature may turn any way."""
        m = cells.place((0, 0, 0), (0, 0, math.radians(90)), 1.5, True, (0, 0, 0), 1).matrix
        half, offset, turns = cells.actor_box_placed(((40, 10, 30), (0, 0, 30)), m)
        self.assertEqual([round(v, 4) for v in half], [60, 15, 45])
        self.assertTrue(turns)
        half, offset, turns = cells.actor_box_placed(((10, 10, 30), (0, 5, 30)), m)
        self.assertEqual([round(v, 4) for v in offset], [0, 7.5, 45])
        self.assertTrue(turns)

    def test_no_box(self):
        none = ((0, 0, 0), (0, 0, 0), False)
        self.assertEqual(cells.actor_box_placed(None, [[1, 0, 0, 0]] * 3), none)


class SettlingTest(unittest.TestCase):
    def setUp(self):
        self.world = world(
            creature("guar", "r\\guar.nif"),
            creature("racer", "r\\guar.nif", flags=8 | actors.CREATURE_FLIES),
            creature("dead racer", "r\\guar.nif", flags=8 | actors.CREATURE_FLIES, health=0),
            creature("dead guar", "r\\guar.nif", health=0),
            creature("old guar", "r\\guar.nif", health=0, persistent=True),
            creature("rock", "r\\rock.nif"),
        )
        self.vfs = Files(
            {
                "meshes\\r\\xguar.nif": boxed((20, 20, 50), (0, 0, 50)),
                "meshes\\r\\xguar.kf": beast_kf(DEATH_KEYS),
                "meshes\\r\\rock.nif": boxed((0, 0, 0), (0, 0, 0)),
            }
        )
        self.c = actors.Creatures(self.world, self.vfs)

    def test_walkers_settle_fliers_and_swimmers_dont(self):
        c = self.c
        self.assertTrue(c.settles("guar", 100.0, 1.0, 0.0))
        self.assertFalse(c.settles("racer", 100.0, 1.0, 0.0))
        self.assertTrue(c.settles("dead racer", 100.0, 1.0, 0.0))  # the dead don't fly
        self.assertFalse(c.settles("rock", 100.0, 1.0, 0.0))  # no box: no collision in OpenMW
        # swimming: 0.9 of its height (100) above its feet below the water
        self.assertFalse(c.settles("guar", -91.0, 1.0, 0.0))
        self.assertTrue(c.settles("guar", -89.0, 1.0, 0.0))
        self.assertTrue(c.settles("guar", -91.0, 1.0, None))  # no water in the cell
        self.assertFalse(c.settles("guar", -46.0, 0.5, 0.0))  # half as tall
        # the dead float where they are, but the long dead lie on the bottom
        self.assertFalse(c.settles("dead guar", -91.0, 1.0, 0.0))
        self.assertTrue(c.settles("old guar", -91.0, 1.0, 0.0))


class CellWaterTest(unittest.TestCase):
    def test_openmws_water(self):
        def header(flags, *subs):
            return named("CELL", "x", sub("DATA", struct.pack("<Iii", flags, 0, 0)), *subs)

        self.assertEqual(actors.cell_water(header(0x00)), 0.0)  # exteriors: always, at 0
        self.assertIsNone(actors.cell_water(header(0x01)))  # an interior without water
        self.assertEqual(
            actors.cell_water(header(0x03, sub("INTV", struct.pack("<i", -40)))), -40.0
        )
        self.assertEqual(
            actors.cell_water(header(0x03, sub("WHGT", struct.pack("<f", 12.5)))), 12.5
        )
        self.assertIsNone(actors.cell_water(header(0x03, sub("WHGT", struct.pack("<f", math.nan)))))


class PlacedCreatureTest(unittest.TestCase):
    def test_creatures_as_placed(self):
        w = world(
            creature("guar", "r\\guar.nif", scale=1.5),
            creature("dead guar", "r\\guar.nif", health=0),
            creature("rat", "r\\rat.nif"),
            interior_with_light(
                "Room",
                0,
                0,
                placed(1, "guar", pos=(0.0, 0.0, 100.0), scale=2.0),
                placed(2, "rat"),
                placed(3, "dead guar", pos=(50.0, 0.0, 20.0)),
            ),
        )
        vfs = Files(
            {
                "meshes\\r\\xguar.nif": boxed((20, 20, 50), (0, 0, 50)),
                "meshes\\r\\xguar.kf": beast_kf(DEATH_KEYS),
                "meshes\\r\\rat.nif": boxed((5, 5, 5), (0, 0, 5)),
            }
        )
        models = ("meshes/r/xguar.gmd", "meshes/r/rat.gmd")
        bounds = {m: ((0.0, 0.0, 0.0), 10.0) for m in models}
        [room] = cells.build_cells(
            w,
            bounds,
            skinned=set(models),
            creatures=actors.Creatures(w, vfs),
            animated={"meshes/r/xguar.gmd"},
        )
        # the skinned rat has nothing to play: it waits, frozen in its bind pose otherwise
        self.assertEqual(sorted(room.models), ["meshes/r/xguar.gmd"])
        guar, _dead = room.models["meshes/r/xguar.gmd"]
        self.assertAlmostEqual(guar.radius, 10.0 * 3.0)  # 2 (the reference) x 1.5 (the record)
        back = cells.read_gcl(room.data)
        self.assertEqual(back["version"], 9)
        boxes = {a["ref"]: a for a in back["actors"]}
        self.assertEqual(len(boxes), 2)
        live = [a for a in back["actors"] if a["half"][0] > 50][0]
        self.assertEqual([round(v, 3) for v in live["half"]], [60, 60, 150])  # x 3
        self.assertEqual([round(v, 3) for v in live["offset"]], [0, 0, 150])
        self.assertAlmostEqual(live["scale"], 2.0)  # the reference's own, not the record's
        self.assertAlmostEqual(live["stride"], 2.0)  # CharacterController::update's scale
        self.assertTrue(all(a["flags"] & cells.ACTOR_SETTLES for a in back["actors"]))
        # the dead one lies there with its collision off (Actors::update)
        dead = [a for a in back["actors"] if a["flags"] & cells.ACTOR_DEAD]
        self.assertEqual(len(dead), 1)
        self.assertNotEqual(dead[0]["ref"], live["ref"])
        # their meshes don't collide: an actor collides by its box
        self.assertTrue(all(f & cells.REF_ID_NO_COLLISION for _n, _f, f in back["ids"]))


class LevelledCreaturesTest(unittest.TestCase):
    """A placed list of levelled creatures is one of its creatures."""

    def build(self, count=40):
        def lev(name, chance, *items, flags=0):
            subs = [sub("DATA", struct.pack("<i", flags)), sub("NNAM", bytes([chance]))]
            subs.append(sub("INDX", struct.pack("<i", len(items))))
            for item, level in items:
                subs += [sub("CNAM", zstring(item)), sub("INTV", struct.pack("<H", level))]
            return named("LEVC", name, *subs)

        flag = sub("FLAG", struct.pack("<I", 0x48))
        w = world(
            named("CREA", "Rat", sub("MODL", zstring("r\\rat.nif")), flag),
            named("CREA", "crab", sub("MODL", zstring("r\\crab.nif")), flag,
                  sub("SCRI", zstring("CrabScript"))),
            named("CREA", "ogrim", sub("MODL", zstring("r\\ogrim.nif")), flag),
            lev("wild", 30, ("rat", 1), ("near water", 1), ("ogrim", 9)),
            lev("near water", 0, ("crab", 1)),
            lev("nobody", 100, ("rat", 1)),
            lev("later", 0, ("ogrim", 9)),
            interior_with_light(
                "Cave",
                0,
                0,
                *[placed(i + 1, "wild", pos=(100.0 * i, 0.0, 5.0)) for i in range(count)],
                placed(98, "nobody"),
                placed(99, "later"),
            ),
        )  # fmt: skip
        nifs = {
            f"meshes\\r\\{n}.nif": boxed((5, 5, 5), (0, 0, 5)) for n in ("rat", "crab", "ogrim")
        }
        bounds = {f"meshes/r/{n}.gmd": ((0.0, 0.0, 0.0), 10.0) for n in ("rat", "crab", "ogrim")}
        [room] = cells.build_cells(w, bounds, creatures=actors.Creatures(w, Files(nifs)))
        return room, cells.read_gcl(room.data)

    def test_picked_as_openmw_does_at_level_1(self):
        room, back = self.build()
        rats, crabs = room.models["meshes/r/rat.gmd"], room.models["meshes/r/crab.gmd"]
        self.assertEqual(sorted(room.models), ["meshes/r/crab.gmd", "meshes/r/rat.gmd"])
        self.assertEqual(room.levelled, len(rats) + len(crabs))
        self.assertTrue(18 <= room.levelled <= 38)  # 30 in 100 are nobody
        self.assertTrue(len(rats) > 5 and len(crabs) > 5)
        # where the list was, as itself: its ID (as the record spells it) and script
        numbers = [number for number, _file, _flags in back["ids"]]
        for a in back["actors"]:
            number, x = numbers[a["ref"]], back["refs"][a["ref"]][3]
            self.assertAlmostEqual(x, 100.0 * (number - 1))
            self.assertIn(back["names"][a["ref"]][1], ("Rat", "crab"))
        self.assertEqual(len(back["actors"]), room.levelled)
        self.assertEqual(len(back["scripted"]), len(crabs))
        self.assertEqual({s["object"] for s in back["scripted"]}, {"crab"})

    def test_the_same_every_time(self):
        self.assertEqual(self.build()[0].data, self.build()[0].data)


if __name__ == "__main__":
    unittest.main()

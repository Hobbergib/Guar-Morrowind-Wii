"""Tests for creatures' idles (actors.py, anim.py's .kf side, and the cells
that place them), checked against OpenMW's Animation::reset,
runAnimation, handleTextKey, addAnimSource and ResetAccumRootCallback, and
correctActorModelPath and CreatureAnimation."""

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
import skin  # noqa: E402
from esm import ContentFile, Header, write_content_file, zstring  # noqa: E402
from loadorder import merge  # noqa: E402
from mesh import build_model, flatten_model, read_gmd, write_gmd  # noqa: E402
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


class GroupTimeTest(unittest.TestCase):
    def test_on_to_the_loop_then_round_it(self):
        g = anim.Group(2.0, 4.5, 2.5, 4.0)
        self.assertEqual(anim.group_time(g, 0.0), 2.0)
        self.assertEqual(anim.group_time(g, 1.5), 3.5)
        self.assertEqual(anim.group_time(g, 2.0), 2.5)  # at the loop stop: back to its start
        self.assertAlmostEqual(anim.group_time(g, 2.75), 3.25)
        self.assertAlmostEqual(anim.group_time(g, 2.0 + 1.5 * 2400 + 0.75), 3.25)  # an hour on

    def test_a_loop_without_length_holds(self):
        self.assertEqual(anim.group_time(anim.Group(0.0, 2.0, 1.0, 1.0), 5.0), 1.0)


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


class ActorAnimationTest(unittest.TestCase):
    def setUp(self):
        self.model = read_nif(beast())
        self.kf = anim.read_kf(read_nif(beast_kf()))

    def test_the_group_drives_the_named_nodes(self):
        tracks, group = anim.actor_animation(self.model, [self.kf])
        self.assertEqual(sorted(tracks), [1, 2])
        self.assertTrue(all(t.group_timed for t in tracks.values()))
        self.assertEqual(group, anim.Group(2.0, 4.5, 2.5, 4.0, accum=1))
        # the node's own transform stays for channels without keys
        self.assertEqual(tracks[2].rest_translation, (0.0, 0.0, -20.0))

    def test_names_match_in_any_case_and_missing_ones_are_skipped(self):
        kf = anim.read_kf(read_nif(beast_kf(root_name="Tail")))
        tracks, group = anim.actor_animation(self.model, [kf])
        self.assertEqual(sorted(tracks), [2])
        self.assertEqual(group.accum, -1)  # Bip01 isn't moved by the group's file

    def test_the_root_is_not_animated(self):
        tracks, _ = anim.actor_animation(read_nif(beast(root="Bip01")), [self.kf])
        self.assertEqual(sorted(tracks), [2])

    def test_the_last_source_with_the_group_plays(self):
        base = anim.read_kf(
            read_nif(
                kf_nif([(0.0, "Idle: Start"), (2.0, "Idle: Stop")], [("Bone Low", keyframes())])
            )
        )
        tracks, group = anim.actor_animation(self.model, [base, self.kf])
        self.assertEqual(group.start, 2.0)  # the creature's own
        tracks, group = anim.actor_animation(self.model, [self.kf, base])
        self.assertEqual(group.start, 0.0)
        self.assertEqual(group.accum, -1)  # the base file doesn't move Bip01

    def test_no_source_with_the_group(self):
        self.assertIsNone(anim.actor_animation(self.model, [self.kf], "jump"))

    def test_only_the_groups_keys_are_kept(self):
        tracks, group = anim.actor_animation(self.model, [self.kf])
        kept = [k[0] for k in tracks[1].translation.keys]
        self.assertEqual(kept, [1.0, 2.0, 3.0, 4.5])  # one either side of 2..4
        whole = anim.actor_animation(self.model, [anim.read_kf(read_nif(beast_kf()))])
        full = anim._track(*self.kf.controllers["bip01"], self.model.records[1])
        full.group_timed = True
        for clock in (0.0, 0.3, 1.0, 1.7, 2.6, 9.9):
            self.assertEqual(
                anim.local_matrix(whole[0][1], clock, group), anim.local_matrix(full, clock, group)
            )


class PoseTest(unittest.TestCase):
    def test_the_movement_root_keeps_only_its_height(self):
        model = read_nif(beast())
        kf = anim.read_kf(read_nif(beast_kf()))
        built = build_model(flatten_model(model, anim.actor_animation(model, [kf])))
        back = read_gmd(write_gmd(built), "beast.gmd")
        self.assertEqual(back.group, built.group)
        self.assertEqual(back.group.accum, 1)  # Bip01's bone
        self.assertTrue(all(t.group_timed for _b, t in back.animation))
        locals_ = anim.bone_locals(back.skin, back.animation, 1.0, back.group)  # idle at 3.0
        self.assertEqual((locals_[1][3], locals_[1][7], locals_[1][11]), (0.0, 0.0, 20.0))
        # Bone Low: 90 degrees at 2.5, none at 4: 60 at 3.0 (row 1: sin, cos)
        self.assertAlmostEqual(locals_[2][4], math.sin(math.radians(60)), places=5)
        self.assertAlmostEqual(locals_[2][5], math.cos(math.radians(60)), places=5)

    def test_the_bounds_hold_the_idle(self):
        model = read_nif(beast())
        kf = anim.read_kf(read_nif(beast_kf()))
        built = read_gmd(
            write_gmd(build_model(flatten_model(model, anim.actor_animation(model, [kf])))), "b"
        )
        corners = [
            skin.apply(m, p)
            for clock in [i * 0.05 for i in range(60)]
            for m in skin.envelope_matrices(
                built.skin, anim.bone_locals(built.skin, built.animation, clock, built.group)
            )
            for p in QUAD
        ]
        reach = max(math.dist(c, built.center) for c in corners)
        self.assertLessEqual(reach, built.radius + 1e-3)


class SectionTest(unittest.TestCase):
    def test_a_group_round_trips(self):
        t = anim.Track(
            1.0, 0.0, 0.0, 4.5, anim.MODE_CYCLE, (1, 0, 0, 0, 1, 0, 0, 0, 1), (0, 0, 0), 1.0
        )
        t.translation = anim.Channel(anim.LINEAR, [(2.0, 1.0, 2.0, 3.0), (3.0, 4.0, 5.0, 6.0)])
        t.group_timed = True
        group = anim.Group(2.0, 4.5, 2.5, 4.0, accum=3)
        data = anim.pack_anim([(3, t)], group)
        self.assertEqual(anim.unpack_group(data), group)
        [(bone, back)] = anim.unpack_anim(data)
        self.assertTrue(back.group_timed)
        self.assertEqual(back.translation.keys, t.translation.keys)
        data = anim.pack_anim([(3, t)], anim.Group(0.0, 1.0, 0.0, 1.0))
        self.assertEqual(anim.unpack_group(data).accum, -1)
        self.assertIsNone(anim.unpack_group(anim.pack_anim([(3, t)])))  # AutoPlay's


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


def creature(name, model, flags=8, scale=None, health=None):
    subs = [sub("MODL", zstring(model)), sub("FLAG", struct.pack("<I", flags))]
    if scale is not None:
        subs.append(sub("XSCL", struct.pack("<f", scale)))
    if health is not None:
        subs.append(sub("NPDT", bytes(40) + struct.pack("<i", health) + bytes(52)))
    return named("CREA", name, *subs)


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
        self.assertEqual(c.pack_name("guar", "idle"), "meshes/r/xguar.gmd")
        self.assertEqual(c.pack_name("guar", "death1"), "meshes/r/xguar.death1.gmd")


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

    def test_placed_square_and_centered_stays_aligned(self):
        m = cells.place((0, 0, 0), (0, 0, math.radians(30)), 2.0, True, (0, 0, 0), 1).matrix
        half, offset = cells.actor_box_placed(((10, 10, 30), (0, 0, 30)), m)
        self.assertEqual([round(v, 4) for v in half], [20, 20, 60])
        self.assertEqual([round(v, 4) for v in offset], [0, 0, 60])

    def test_placed_long_or_off_center_is_the_box_round_it_turned(self):
        m = cells.place((0, 0, 0), (0, 0, math.radians(90)), 1.0, True, (0, 0, 0), 1).matrix
        half, offset = cells.actor_box_placed(((40, 10, 30), (0, 5, 30)), m)
        self.assertEqual([round(v, 4) for v in half], [10, 40, 30])
        self.assertAlmostEqual(math.hypot(offset[0], offset[1]), 5.0)
        self.assertEqual(round(offset[2], 4), 30)

    def test_no_box(self):
        self.assertEqual(cells.actor_box_placed(None, [[1, 0, 0, 0]] * 3), ((0, 0, 0), (0, 0, 0)))


class SettlingTest(unittest.TestCase):
    def setUp(self):
        self.world = world(
            creature("guar", "r\\guar.nif"),
            creature("racer", "r\\guar.nif", flags=8 | actors.CREATURE_FLIES),
            creature("dead racer", "r\\guar.nif", flags=8 | actors.CREATURE_FLIES, health=0),
            creature("dead guar", "r\\guar.nif", health=0),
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

    def test_the_dead_lie_in_their_death(self):
        c = self.c
        self.assertEqual(c.group("guar", 0.0, 1.0, 0.0), "idle")
        self.assertEqual(c.group("dead guar", 0.0, 1.0, 0.0), "death1")
        self.assertEqual(c.group("dead guar", -200.0, 1.0, 0.0), "swimdeath")
        self.assertEqual(c.groups("guar"), {"walk", "idle", "death1", "swimdeath"})

    def test_a_death_held_at_its_end(self):
        model = read_nif(beast())
        kf = anim.read_kf(read_nif(beast_kf(DEATH_KEYS)))
        _tracks, group = anim.actor_animation(model, [kf], "death1", last_pose=True)
        self.assertEqual((group.start, group.loop_start, group.loop_stop), (6.0, 6.0, 6.0))
        self.assertEqual(anim.group_time(group, 0.0), 6.0)
        self.assertEqual(anim.group_time(group, 99.0), 6.0)

    def test_what_pack_build_converts(self):
        w = world(
            creature("guar", "r\\guar.nif"),
            creature("dead guar", "r\\guar.nif", health=0),
            creature("rock", "r\\rock.nif"),
            interior_with_light("Room", 0, 0, placed(1, "dead guar")),
        )
        jobs = actors.Creatures(w, self.vfs).jobs(w)
        self.assertEqual(
            jobs,
            {
                "meshes\\r\\xguar.nif": [
                    ("idle", ["meshes\\r\\xguar.kf"]),
                    ("death1", ["meshes\\r\\xguar.kf"]),
                ]
            },
        )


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
        models = ("meshes/r/xguar.gmd", "meshes/r/xguar.death1.gmd", "meshes/r/rat.gmd")
        bounds = {m: ((0.0, 0.0, 0.0), 10.0) for m in models}
        [room] = cells.build_cells(
            w,
            bounds,
            skinned=set(models),
            creatures=actors.Creatures(w, vfs),
            idling={"meshes/r/xguar.gmd", "meshes/r/xguar.death1.gmd"},
        )
        # the skinned rat has nothing to play: it waits, frozen in its bind pose otherwise
        self.assertEqual(sorted(room.models), ["meshes/r/xguar.death1.gmd", "meshes/r/xguar.gmd"])
        [guar] = room.models["meshes/r/xguar.gmd"]
        self.assertAlmostEqual(guar.radius, 10.0 * 3.0)  # 2 (the reference) x 1.5 (the record)
        back = cells.read_gcl(room.data)
        self.assertEqual(back["version"], 7)
        boxes = {a["ref"]: a for a in back["actors"]}
        self.assertEqual(len(boxes), 2)
        live = [a for a in back["actors"] if a["half"][0] > 50][0]
        self.assertEqual([round(v, 3) for v in live["half"]], [60, 60, 150])  # x 3
        self.assertEqual([round(v, 3) for v in live["offset"]], [0, 0, 150])
        self.assertAlmostEqual(live["scale"], 2.0)  # the reference's own, not the record's
        self.assertTrue(all(a["flags"] & cells.ACTOR_SETTLES for a in back["actors"]))
        # the dead one lies there with its collision off (Actors::update)
        dead = [a for a in back["actors"] if a["flags"] & cells.ACTOR_DEAD]
        self.assertEqual(len(dead), 1)
        self.assertNotEqual(dead[0]["ref"], live["ref"])
        # their meshes don't collide: an actor collides by its box
        self.assertTrue(all(f & cells.REF_ID_NO_COLLISION for _n, _f, f in back["ids"]))


if __name__ == "__main__":
    unittest.main()

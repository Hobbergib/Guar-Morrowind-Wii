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
from test_nif import QUAD, nif, shape, tri_shape_data  # noqa: E402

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
    """A VFS: just which files exist."""

    def __init__(self, *names):
        self.names = {n.lower() for n in names}

    def __contains__(self, name):
        return name.lower() in self.names


class CreatureModelTest(unittest.TestCase):
    def test_the_x_model_when_its_kf_exists(self):
        vfs = Files("meshes\\r\\xguar.kf")
        self.assertEqual(
            actors.corrected_model("meshes\\r\\guar.nif", vfs), ("meshes\\r\\xguar.nif", True)
        )
        self.assertEqual(
            actors.corrected_model("meshes\\r\\rat.nif", vfs), ("meshes\\r\\rat.nif", False)
        )

    def world(self, *records):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "Morrowind.esm"
            write_content_file(path, Header(), list(records))
            return merge([ContentFile.load(path)])

    def test_animation_sources_in_openmws_order(self):
        world = self.world(
            named(
                "CREA",
                "guar",
                sub("MODL", zstring("r\\Guar.nif")),
                sub("FLAG", struct.pack("<I", 8)),
            ),
            named(
                "CREA",
                "skeleton",
                sub("MODL", zstring("r\\Skeleton.nif")),
                sub("FLAG", struct.pack("<I", 9)),  # bipedal
                sub("XSCL", struct.pack("<f", 1.5)),
            ),
            named(
                "CREA",
                "liche",
                sub("MODL", zstring("r\\liche.nif")),
                sub("FLAG", struct.pack("<I", 9)),
            ),
            named(
                "CREA",
                "rock",
                sub("MODL", zstring("r\\rock.nif")),
                sub("FLAG", struct.pack("<I", 8)),
            ),
        )
        vfs = Files("meshes\\r\\xguar.kf", "meshes\\r\\xskeleton.kf", "meshes\\xbase_anim.kf")
        models, sources = actors.creature_animations(world, vfs)
        self.assertEqual(models["guar"], ("meshes/r/xguar.gmd", 1.0))
        self.assertEqual(models["skeleton"], ("meshes/r/xskeleton.gmd", 1.5))
        self.assertEqual(models["liche"], ("meshes/r/liche.gmd", 1.0))
        self.assertEqual(models["rock"], ("meshes/r/rock.gmd", 1.0))
        self.assertEqual(
            sources,
            {
                "meshes\\r\\xguar.nif": ["meshes\\r\\xguar.kf"],
                "meshes\\r\\xskeleton.nif": ["meshes\\xbase_anim.kf", "meshes\\r\\xskeleton.kf"],
                "meshes\\r\\liche.nif": ["meshes\\xbase_anim.kf"],
            },
        )


class PlacedCreatureTest(unittest.TestCase):
    def test_creatures_stand_in_their_idle_at_their_records_scale(self):
        records = [
            named("CREA", "guar", sub("MODL", zstring("r\\guar.nif"))),
            named("CREA", "rat", sub("MODL", zstring("r\\rat.nif"))),
            interior_with_light("Room", 0, 0, placed(1, "guar", scale=2.0), placed(2, "rat")),
        ]
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "Morrowind.esm"
            write_content_file(path, Header(), records)
            world = merge([ContentFile.load(path)])
        bounds = {m: ((0.0, 0.0, 0.0), 10.0) for m in ("meshes/r/xguar.gmd", "meshes/r/rat.gmd")}
        room = {
            c.label: c
            for c in cells.build_cells(
                world,
                bounds,
                skinned={"meshes/r/xguar.gmd", "meshes/r/rat.gmd"},
                actor_models={"guar": ("meshes/r/xguar.gmd", 1.5)},
                idling={"meshes/r/xguar.gmd"},
            )
        }["Room"]
        # the skinned rat has no idle yet: it waits, frozen in its bind pose otherwise
        self.assertEqual(sorted(room.models), ["meshes/r/xguar.gmd"])
        [guar] = room.models["meshes/r/xguar.gmd"]
        self.assertAlmostEqual(guar.radius, 10.0 * 3.0)  # 2 (the reference) x 1.5 (the record)


if __name__ == "__main__":
    unittest.main()

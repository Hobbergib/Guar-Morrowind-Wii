"""Tests for actors' shared animations (animset.py, .gan files), checked
against OpenMW's Animation::play, reset, getVelocity and calcAnimVelocity,
and against anim.py's exact interpolation (OpenMW's ValueInterpolator)."""

import math
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import anim  # noqa: E402
import animset  # noqa: E402
import cells  # noqa: E402
import skin  # noqa: E402
from mesh import (  # noqa: E402
    GMD_HEADER,
    build_model,
    flatten_model,
    local_transform,
    read_gmd,
    write_gmd,
)
from nif import read_nif  # noqa: E402
from test_actors import KEYS, beast, beast_kf, turn_z  # noqa: E402
from test_anim import keyframes  # noqa: E402
from test_firstperson import kf_nif  # noqa: E402
from test_nif import QUAD  # noqa: E402

GROUPS = ("walk", "idle")


def kf(data):
    return anim.read_kf(read_nif(data))


def beast_set(*sources, groups=GROUPS, held=()):
    return animset.build(read_nif(beast()), [kf(s) for s in sources or (beast_kf(),)], groups, held)


def heading(m):
    """The turn about z of a 3x4 matrix, in degrees."""
    return math.degrees(math.atan2(m[4], m[0]))


class BuildTest(unittest.TestCase):
    def test_groups_run_on_their_own_clocks(self):
        s = beast_set()
        self.assertEqual([g.name for g in s.groups], ["walk", "idle"])
        idle = s.group("idle")
        self.assertEqual((idle.start, idle.length), (2.0, 2.5))
        self.assertEqual((idle.loop_start, idle.loop_stop), (0.5, 2.0))
        self.assertEqual([b.name for b in s.bones], ["Bip01", "Bone Low"])
        self.assertEqual(s.accum, 0)

    def test_what_plays_between_the_keys_is_what_openmw_interpolates(self):
        s, nif = beast_set(), read_nif(beast())
        source = kf(beast_kf())
        for g in s.groups:
            for bone, name in enumerate(("bip01", "bone low")):
                exact = anim.controller_track(*source.controllers[name], nif.records[bone + 1])
                for i in range(51):
                    t = g.length * i / 50
                    want = anim.local_matrix(exact, g.start + t)
                    got = animset.bone_local(s, g, bone, t)
                    if bone == 0:  # the movement root's sideways part moves the actor
                        want[3] = want[7] = 0.0
                    self.assertLess(max(abs(a - b) for a, b in zip(want, got)), 0.02)

    def test_the_ends_are_keys_of_their_own(self):
        track = beast_set().group("idle").tracks[0]
        # Bip01's keys at 2, 3 and 4.5 s: from the group's start, in ticks
        self.assertEqual([t for t, _v in track.translations], [0, 120, 300])
        walk = beast_set().group("walk").tracks[1]
        self.assertEqual(len(walk.rotations), 1)  # it doesn't turn in the walk

    def test_velocity_is_the_roots_along_the_ground(self):
        s = beast_set()
        self.assertAlmostEqual(s.group("walk").velocity, 300.0, places=3)
        # from idle's last loop start (2.5) to its loop stop (4): 20 to 40/3
        self.assertAlmostEqual(s.group("idle").velocity, abs(20 - 40 / 3) / 1.5, places=3)

    def test_velocity_looks_at_earlier_files_when_it_finds_none(self):
        # As xbase_anim_female.kf: a group of its own that stands still.
        still = kf_nif([(0.0, "Walk: Start"), (1.0, "Walk: Stop")], [("Bone Low", keyframes())])
        s = beast_set(beast_kf(), still)
        self.assertEqual(s.group("walk").length, 1.0)
        self.assertAlmostEqual(s.group("walk").velocity, 300.0, places=3)

    def test_the_last_file_with_a_group_plays_it(self):
        own = kf_nif(
            [(0.0, "Walk: Start"), (2.0, "Walk: Stop")],
            [("Bone Low", keyframes(rotations=(1, [(0.0,) + turn_z(0), (2.0,) + turn_z(40)])))],
        )
        s = beast_set(beast_kf(), own)
        walk = s.group("walk")
        self.assertEqual(walk.length, 2.0)
        self.assertIsNone(walk.tracks[0])  # that file doesn't move Bip01
        self.assertAlmostEqual(heading(animset.bone_local(s, walk, 1, 1.0)), 20.0, places=1)
        self.assertEqual(s.group("idle").start, 2.0)  # still the first file's

    def test_a_sampled_curve_keeps_time(self):
        # A length whose floats come to a hair over a whole number of ticks
        # (the cliff racer's turnright): each sample is on its own tick.
        start, stop = 15.800000190734863, 18.066667556762695
        slide = [(0.0, 0, 0, 0, 0, 0, 100, 0, 0, 100), (20.0, 0, 0, 2000, 0, 0, 100, 0, 0, 100)]
        data = kf_nif(
            [(start, "Walk: Start"), (stop, "Walk: Stop")],
            [("Bone Low", keyframes(translations=(2, slide)))],
            stop=20.0,
        )
        s = beast_set(data)
        exact = anim.controller_track(
            *kf(data).controllers["bone low"], read_nif(beast()).records[2]
        )
        for i in range(273):
            want = anim.local_matrix(exact, start + i / 120)[11]
            self.assertAlmostEqual(
                animset.bone_local(s, s.group("walk"), 0, i / 120)[11], want, delta=0.02
            )

    def test_far_apart_turns_stay_spherical(self):
        keys = [(0.0,) + turn_z(0), (1.0,) + turn_z(170)]
        s = beast_set(
            kf_nif(
                [(0.0, "Walk: Start"), (1.0, "Walk: Stop")],
                [("Bone Low", keyframes(rotations=(1, keys)))],
            )
        )
        walk = s.group("walk")
        for i in range(101):
            got = heading(animset.bone_local(s, walk, 0, i / 100))
            self.assertAlmostEqual(got, 1.7 * i, delta=0.1)

    def test_a_turn_goes_the_short_way_whatever_the_signs(self):
        flipped = tuple(-x for x in turn_z(20))
        keys = [(0.0,) + turn_z(0), (1.0,) + flipped]
        s = beast_set(
            kf_nif(
                [(0.0, "Walk: Start"), (1.0, "Walk: Stop")],
                [("Bone Low", keyframes(rotations=(1, keys)))],
            )
        )
        got = heading(animset.bone_local(s, s.group("walk"), 0, 0.5))
        self.assertAlmostEqual(got, 10.0, places=1)

    def test_a_curve_is_followed_between_its_keys(self):
        # Quadratic keys (value, in, out), as a cliff racer's wings: up 10 and
        # back within two frames.
        curve = [
            (0.0, 0, 0, 0, 0, 0, 0, 0, 0, 10),
            (1 / 30, 0, 0, 10, 0, 0, 0, 0, 0, 0),
            (2 / 30, 0, 0, 0, 0, 0, -10, 0, 0, 0),
            (1.0, 0, 0, 0, 0, 0, 0, 0, 0, 0),
        ]
        data = kf_nif(
            [(0.0, "Walk: Start"), (1.0, "Walk: Stop")],
            [("Bone Low", keyframes(translations=(2, curve)))],
        )
        s = beast_set(data)
        exact = anim.controller_track(
            *kf(data).controllers["bone low"], read_nif(beast()).records[2]
        )
        for i in range(240):
            t = i / 240
            want = anim.local_matrix(exact, t)[11]
            self.assertAlmostEqual(
                animset.bone_local(s, s.group("walk"), 0, t)[11], want, delta=0.5
            )

    def test_a_death_is_its_last_pose(self):
        s = beast_set(groups=("walk",), held=("idle",))
        idle = s.group("idle")
        self.assertEqual((idle.length, idle.loop_start, idle.loop_stop), (0.0, 0.0, 0.0))
        self.assertEqual(idle.start, 4.5)
        self.assertEqual([len(t.translations + t.rotations) for t in idle.tracks], [1, 1])

    def test_names_match_in_any_case_and_missing_ones_are_skipped(self):
        s = beast_set(beast_kf(root_name="Tail"))
        self.assertEqual([b.name for b in s.bones], ["Bone Low"])
        self.assertEqual(s.accum, -1)  # nothing moves Bip01
        self.assertEqual(s.group("walk").velocity, 0.0)

    def test_the_files_root_is_not_animated(self):
        s = animset.build(read_nif(beast(root="Bip01")), [kf(beast_kf())], GROUPS, ())
        self.assertEqual([b.name for b in s.bones], ["Bone Low"])

    def test_none_of_the_groups_is_no_set(self):
        self.assertIsNone(beast_set(groups=("fly",)))

    def test_names(self):
        x, kna = "meshes\\xbase_anim.kf", "meshes\\xbase_animkna"
        self.assertEqual(animset.pack_name("meshes\\xbase_anim.nif", [x]), "anims/xbase_anim.gan")
        self.assertEqual(
            animset.pack_name(kna + ".nif", [x, kna + ".kf", "meshes\\xargonian_swimkna.kf"]),
            "anims/xbase_animkna+xargonian_swimkna.gan",
        )
        self.assertEqual(
            animset.pack_name("meshes\\r\\xRust Rat.nif", ["meshes\\r\\xrust rat.kf"]),
            "anims/r/xrust rat.gan",
        )


class ModelTest(unittest.TestCase):
    def setUp(self):
        self.nif = read_nif(beast())
        self.set = beast_set()
        self.set.name = "anims/r/xbeast.gan"
        self.set.paths = animset.node_paths(self.nif, self.set, local_transform)
        self.data = write_gmd(build_model(flatten_model(self.nif, self.set)))
        self.model = read_gmd(self.data, "beast.gmd")

    def test_a_model_names_its_set_and_knows_its_bones_in_it(self):
        m = self.model
        self.assertEqual(m.set_name, "anims/r/xbeast.gan")
        names = [bone["name"] for bone in m.skin["bones"]]
        self.assertEqual([names[i] for i, at in enumerate(m.set_map) if at == 0], ["Bip01"])
        self.assertEqual([names[i] for i, at in enumerate(m.set_map) if at == 1], ["Bone Low"])
        self.assertEqual(m.set_map[names.index("Body")], -1)  # hangs on Bone Low, still
        self.assertEqual(cells.model_set(self.data), "anims/r/xbeast.gan")
        self.assertFalse(cells.model_skinned(self.data))  # moved by its bones, not skinned

    def test_its_bounds_hold_every_group(self):
        m, furthest = self.model, 0.0
        for group in self.set.groups:
            for i in range(41):
                locals_ = animset.bone_locals(
                    m.skin, m.set_map, self.set, group, group.length * i / 40
                )
                for matrix in skin.envelope_matrices(m.skin, locals_):
                    for p in QUAD:
                        furthest = max(furthest, math.dist(skin.apply(matrix, p), m.center))
        self.assertGreater(furthest, 1.0)
        self.assertLessEqual(furthest, m.radius + 1e-3)
        self.assertLess(m.radius, furthest + 20.0)  # a bound, but not a loose one

    def test_a_set_that_moves_none_of_its_bones_isnt_named(self):
        plain = flatten_model(self.nif)
        self.assertIsNone(plain.actor)
        self.assertEqual(read_gmd(write_gmd(build_model(plain)), "b").set_name, "")

    def test_a_damaged_reference_is_refused(self):
        at, size = GMD_HEADER.unpack_from(self.data)[22:24]
        section = self.data[at : at + size]
        self.assertEqual(anim.unpack_set_ref(section, 4)[0], "anims/r/xbeast.gan")
        for offset, value in ((16, 0xFFFF), (20, 0xFFFF), (20, 25)):
            broken = bytearray(section)
            struct.pack_into(">I", broken, offset, value)
            with self.assertRaises((ValueError, struct.error)):
                anim.unpack_set_ref(bytes(broken), 4)


class ReduceTest(unittest.TestCase):
    def test_keys_between_others_go(self):
        keys = [(i, (float(i), 0.0, 0.0)) for i in range(50)]
        self.assertEqual(animset._reduce(keys, 0.001), [keys[0], keys[-1]])

    def test_a_corner_stays(self):
        keys = [(i, (float(min(i, 20)), 0.0, 0.0)) for i in range(50)]
        self.assertEqual([t for t, _v in animset._reduce(keys, 0.001)], [0, 20, 49])

    def test_the_turn_between_two_rotations(self):
        self.assertAlmostEqual(math.degrees(animset._turn(turn_z(0), turn_z(90))), 90.0, places=6)


class FileTest(unittest.TestCase):
    def test_round_trip(self):
        s = beast_set(held=("walk",))
        back = animset.unpack_set(animset.pack_set(s))
        self.assertEqual([g.name for g in back.groups], [g.name for g in s.groups])
        self.assertEqual(back.accum, s.accum)
        self.assertEqual([b.name for b in back.bones], ["bip01", "bone low"])
        self.assertEqual([b.translation for b in back.bones], [b.translation for b in s.bones])
        for a, b in zip(s.groups, back.groups):
            self.assertAlmostEqual(a.velocity, b.velocity, places=4)
            for bone in range(2):
                for t in (0.0, 0.3 * a.length, a.length):
                    for x, y in zip(
                        animset.bone_local(s, a, bone, t), animset.bone_local(back, b, bone, t)
                    ):
                        self.assertAlmostEqual(x, y, delta=1e-4)

    def test_equal_keys_are_kept_once(self):
        data = animset.pack_set(beast_set(groups=("idle",)))
        twice = animset.pack_set(beast_set(groups=("idle", "idle")))
        self.assertLess(len(twice) - len(data), 100)

    def test_a_damaged_file_is_refused(self):
        data = bytearray(animset.pack_set(beast_set()))
        for at, value in ((0, b"XXXX"), (4, b"\0\7"), (6, b"\1\0"), (10, b"\0\7")):
            broken = bytearray(data)
            broken[at : at + len(value)] = value
            with self.assertRaises((ValueError, struct.error)):
                animset.unpack_set(bytes(broken))
        with self.assertRaises((ValueError, struct.error)):
            animset.unpack_set(bytes(data[: len(data) // 2]))

    def test_the_test_beasts_keys(self):
        self.assertEqual(KEYS[2], (2.0, "idle: start"))  # what the times above rest on


if __name__ == "__main__":
    unittest.main()

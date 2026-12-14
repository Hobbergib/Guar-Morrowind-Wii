"""Tests for anim.py and animated models in mesh.py: keyframe animations a
model plays by itself (AutoPlay), checked against OpenMW's
ControllerFunction, ValueInterpolator and KeyframeController."""

import math
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import anim  # noqa: E402
import skin  # noqa: E402
from cells import model_skinned  # noqa: E402
from mesh import (  # noqa: E402
    ATTR_MATRIX,
    GMD_HEADER,
    MeshError,
    build_model,
    flatten_model,
    read_gmd,
    write_gmd,
)
from nif import read_nif  # noqa: E402
from test_firstperson import key_map  # noqa: E402
from test_nif import (  # noqa: E402
    IDENTITY,
    QUAD,
    boolean,
    f32,
    i32,
    links,
    nif,
    object_net,
    shape,
    tri_shape_data,
    u16,
    u32,
)
from test_skin import skin_bone  # noqa: E402

AUTOPLAY_FLAGS = 0x0C | anim.AUTOPLAY


def node_with(name, children=(), flags=0x0C, controller=-1, translation=(0, 0, 0)):
    """A node with its flags and controller given."""
    out = object_net(name, controller=controller) + u16(flags) + f32(*translation)
    out += f32(*IDENTITY) + f32(1.0) + f32(0, 0, 0) + links() + boolean(False)
    return out + links(*children) + links()


def controller(data, flags=0x08, frequency=1.0, phase=0.0, start=0.0, stop=2.0, nxt=-1):
    """An NiKeyframeController: active (0x08) and cycling by default."""
    return i32(nxt) + u16(flags) + f32(frequency, phase, start, stop) + i32(-1) + i32(data)


def keyframes(rotations=None, translations=None, scales=None):
    """NiKeyframeData from (kind, keys) per channel (None: no keys)."""

    def part(ch):
        return key_map(*ch) if ch else u32(0)

    return part(rotations) + part(translations) + part(scales)


SWING = (1, [(0.0, 0.0, 0.0, 0.0), (1.0, 100.0, 0.0, 0.0), (2.0, 0.0, 0.0, 0.0)])


def lantern(root_type="NiBSAnimationNode", root_flags=AUTOPLAY_FLAGS, ctrl_flags=0x08, data=None):
    """A quad under "Swing", which an AutoPlay root's keyframe controller
    slides 100 along x and back over two seconds."""
    return nif(
        [
            (root_type, node_with("Lantern", [1], flags=root_flags)),
            ("NiNode", node_with("Swing", [2], controller=4)),
            ("NiTriShape", shape("Glass", 3)),
            ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2), (0, 2, 3)])),
            ("NiKeyframeController", controller(5, flags=ctrl_flags)),
            ("NiKeyframeData", data if data is not None else keyframes(translations=SWING)),
        ]
    )


def track(**kw):
    base = dict(
        frequency=1.0,
        phase=0.0,
        start=0.0,
        stop=2.0,
        mode=anim.MODE_CYCLE,
        rest_rotation=IDENTITY,
        rest_translation=(0.0, 0.0, 0.0),
        rest_scale=1.0,
    )
    base.update(kw)
    return anim.Track(**base)


def posed(model, clock):
    """Every corner of the skinned batches as the Wii draws it at clock."""
    envelopes = skin.envelope_matrices(
        model.skin, anim.bone_locals(model.skin, model.animation, clock)
    )
    out = {}
    for batch in model.batches:
        if not batch.attributes & ATTR_MATRIX:
            continue
        for corner in batch.indices:
            q = model.positions[corner[1]]
            p = tuple(model.center[k] + q[k] * model.scale for k in range(3))
            out[corner[1]] = skin.apply(envelopes[batch.palette[corner[0] // 3]], p)
    return out


class ControllerTimeTest(unittest.TestCase):
    """OpenMW's ControllerFunction::calculate."""

    def test_inside_the_range_it_is_the_clock(self):
        t = track(frequency=2.0, phase=0.5, start=0.0, stop=10.0)
        self.assertAlmostEqual(anim.controller_time(t, 1.0), 2.5)

    def test_cycle_wraps(self):
        t = track(start=1.0, stop=3.0)
        self.assertAlmostEqual(anim.controller_time(t, 3.5), 1.5)
        self.assertAlmostEqual(anim.controller_time(t, 0.5), 2.5)  # before start: wraps back

    def test_reverse_goes_back_every_other_cycle(self):
        t = track(start=0.0, stop=2.0, mode=anim.MODE_REVERSE)
        self.assertAlmostEqual(anim.controller_time(t, 2.5), 1.5)  # odd cycle: backwards
        self.assertAlmostEqual(anim.controller_time(t, 4.5), 0.5)  # even: forwards
        self.assertAlmostEqual(anim.controller_time(t, -0.5), 0.5)  # cycle -1: backwards

    def test_constant_holds_the_ends(self):
        t = track(start=0.0, stop=2.0, mode=anim.MODE_CONSTANT)
        self.assertEqual(anim.controller_time(t, 5.0), 2.0)
        self.assertEqual(anim.controller_time(t, -1.0), 0.0)

    def test_an_empty_range_stays_at_its_start(self):
        t = track(start=1.0, stop=1.0)
        self.assertEqual(anim.controller_time(t, 7.0), 1.0)

    def test_period(self):
        self.assertEqual(track(frequency=2.0).period(), 1.0)
        self.assertEqual(track(mode=anim.MODE_REVERSE).period(), 4.0)
        self.assertEqual(track(frequency=0.0).period(), 0.0)


class InterpolateTest(unittest.TestCase):
    """OpenMW's ValueInterpolator::interpKey."""

    def test_linear_and_the_ends(self):
        ch = anim.Channel(anim.LINEAR, [(0.0, 0.0), (2.0, 10.0)])
        self.assertAlmostEqual(anim.interpolate(ch, 0.5)[0], 2.5)
        self.assertEqual(anim.interpolate(ch, -1.0), (0.0,))
        self.assertEqual(anim.interpolate(ch, 3.0), (10.0,))

    def test_constant_steps_past_halfway(self):
        ch = anim.Channel(anim.CONSTANT, [(0.0, 0.0), (2.0, 10.0)])
        self.assertEqual(anim.interpolate(ch, 1.0), (0.0,))
        self.assertEqual(anim.interpolate(ch, 1.1), (10.0,))

    def test_hermite_follows_its_tangents(self):
        # value 0 -> 1 with zero tangents: smoothstep, 0.5 at the middle
        ch = anim.Channel(anim.HERMITE, [(0.0, 0.0, 0.0, 0.0), (1.0, 1.0, 0.0, 0.0)])
        self.assertAlmostEqual(anim.interpolate(ch, 0.5)[0], 0.5)
        self.assertAlmostEqual(anim.interpolate(ch, 0.25)[0], 0.15625)
        # tangents of 1 each: a straight line
        ch = anim.Channel(anim.HERMITE, [(0.0, 0.0, 1.0, 1.0), (1.0, 1.0, 1.0, 1.0)])
        self.assertAlmostEqual(anim.interpolate(ch, 0.25)[0], 0.25)

    def test_rotations_slerp_the_short_way(self):
        half = math.sqrt(0.5)
        ch = anim.Channel(anim.LINEAR, [(0.0, 1.0, 0.0, 0.0, 0.0), (1.0, half, 0.0, 0.0, half)])
        w, x, y, z = anim.interpolate(ch, 0.5)
        self.assertAlmostEqual(w, math.cos(math.radians(22.5)))
        self.assertAlmostEqual(z, math.sin(math.radians(22.5)))
        # the same rotation written negated still goes the short way
        ch = anim.Channel(anim.LINEAR, [(0.0, 1.0, 0.0, 0.0, 0.0), (1.0, -half, 0.0, 0.0, -half)])
        w, x, y, z = anim.interpolate(ch, 0.5)
        self.assertAlmostEqual(abs(w), math.cos(math.radians(22.5)))

    def test_quaternion_matrix_is_a_turn_about_z(self):
        half = math.sqrt(0.5)
        m = anim.quaternion_matrix((half, 0.0, 0.0, half))  # 90 degrees about z
        x = (m[0] * 1 + m[1] * 0, m[3] * 1 + m[4] * 0)
        self.assertAlmostEqual(x[0], 0.0)
        self.assertAlmostEqual(x[1], 1.0)  # x turns to y


class TcbTest(unittest.TestCase):
    def test_tangents_as_openmw_works_them_out(self):
        # tension, continuity and bias 0: the middle key's tangents are the
        # average of its neighbours' differences, scaled by its share of time
        keys = [(0.0, 0.0, 0, 0, 0), (1.0, 2.0, 0, 0, 0), (3.0, 3.0, 0, 0, 0)]
        out = anim._tcb_tangents(keys, 1)
        _t, _v, tin, tout = out[1]
        self.assertAlmostEqual(tin, (2.0 + 1.0) * 1.0 / 3.0)
        self.assertAlmostEqual(tout, (2.0 + 1.0) * 2.0 / 3.0)
        self.assertAlmostEqual(out[0][2], 2.0)  # ends: their one difference
        self.assertAlmostEqual(out[2][3], 1.0)


class FindingTracksTest(unittest.TestCase):
    def test_an_autoplay_node_animates_its_children(self):
        nif_file = read_nif(lantern())
        tracks = anim.autoplay_tracks(nif_file)
        self.assertEqual(list(tracks), [1])
        self.assertEqual(tracks[1].translation.keys[1], (1.0, 100.0, 0.0, 0.0))

    def test_without_autoplay_nothing_plays(self):
        self.assertEqual(anim.autoplay_tracks(read_nif(lantern(root_flags=0x0C))), {})
        self.assertEqual(anim.autoplay_tracks(read_nif(lantern(root_type="NiNode"))), {})

    def test_an_inactive_controller_waits(self):
        self.assertEqual(anim.autoplay_tracks(read_nif(lantern(ctrl_flags=0))), {})

    def test_keys_of_no_channel_leave_it_at_rest(self):
        self.assertEqual(anim.autoplay_tracks(read_nif(lantern(data=keyframes()))), {})

    def test_xyz_rotations_are_sampled_into_quaternions(self):
        z_turn = key_map(1, [(0.0, 0.0), (1.0, math.pi / 2)])
        data = u32(1) + u32(4) + u32(0) + u32(0) + u32(0) + z_turn + u32(0) + u32(0)
        tracks = anim.autoplay_tracks(read_nif(lantern(data=data)))
        rot = tracks[1].rotation
        self.assertEqual(len(rot.keys), anim.XYZ_SAMPLES_PER_SECOND + 1)
        w, x, y, z = anim.interpolate(rot, 1.0)
        self.assertAlmostEqual(w, math.sqrt(0.5), places=5)
        self.assertAlmostEqual(z, math.sqrt(0.5), places=5)


class AnimatedModelTest(unittest.TestCase):
    def build(self, data):
        return read_gmd(write_gmd(build_model(flatten_model(read_nif(data)))))

    def test_a_rigid_part_under_an_animated_node_is_posed_as_a_bone(self):
        data = write_gmd(build_model(flatten_model(read_nif(lantern()))))
        self.assertEqual(int.from_bytes(data[4:6], "big"), 4)
        self.assertFalse(model_skinned(data))  # placed actors with it aren't held back
        model = read_gmd(data)
        self.assertTrue(model.batches[0].attributes & ATTR_MATRIX)
        names = [b["name"] for b in model.skin["bones"]]
        self.assertEqual(names, ["Lantern", "Swing", "Glass"])
        self.assertEqual([bone for bone, _t in model.animation], [1])
        at_rest, swung = posed(model, 0.0), posed(model, 1.0)
        for i, corner in at_rest.items():
            for k in range(3):
                self.assertAlmostEqual(corner[k], QUAD[i][k], delta=0.01)
                moved = QUAD[i][k] + (100.0 if k == 0 else 0.0)
                self.assertAlmostEqual(swung[i][k], moved, delta=0.01)
        self.assertAlmostEqual(posed(model, 2.5)[0][0], QUAD[0][0] + 50.0, delta=0.01)

    def test_the_bounds_hold_the_whole_swing(self):
        model = self.build(lantern())
        center = model.center
        for clock in (0.0, 0.5, 1.0, 1.5):
            for p in posed(model, clock).values():
                self.assertLessEqual(math.dist(p, center), model.radius + 1e-3)

    def test_a_fast_track_beside_a_slow_one_stays_inside_the_bounds(self):
        """A slow sway (61 s) and, on another part, a quick jab out to 300
        and back (0.3 s): the longest cycle's samples step over the jab's
        peak, the jab's own keys don't."""
        jab = (1, [(0.0, 0.0, 0.0, 0.0), (0.15, 300.0, 0.0, 0.0), (0.3, 0.0, 0.0, 0.0)])
        sway = (1, [(0.0, 0.0, 0.0, 0.0), (30.5, 0.0, 10.0, 0.0), (61.0, 0.0, 0.0, 0.0)])
        data = nif(
            [
                ("NiBSAnimationNode", node_with("Root", [1, 2], flags=AUTOPLAY_FLAGS)),
                ("NiNode", node_with("Slow", [3], controller=5)),
                ("NiNode", node_with("Fast", [4], controller=6)),
                ("NiTriShape", shape("SlowPart", 7)),
                ("NiTriShape", shape("FastPart", 7)),
                ("NiKeyframeController", controller(8, stop=61.0)),
                ("NiKeyframeController", controller(9, stop=0.3)),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2), (0, 2, 3)])),
                ("NiKeyframeData", keyframes(translations=sway)),
                ("NiKeyframeData", keyframes(translations=jab)),
            ]
        )
        model = self.build(data)
        for clock in (0.15, 30.65, 61.15):
            for p in posed(model, clock).values():
                self.assertLessEqual(math.dist(p, model.center), model.radius + 1e-3)

    def test_the_bounds_sit_on_a_part_away_from_the_root(self):
        """A part whose own node stands 1,000 along x: stored in its node's
        space (near 0), drawn out there; the sphere is centered where it's
        drawn, not at 0 with a radius of 1,000."""
        # lantern()'s, its glass's own node moved out: a shape is a node's
        # fields without the child links, then its data and skin
        glass = node_with("Glass", translation=(1000, 0, 0))[: -len(links() + links())]
        glass += i32(3) + i32(-1)
        moved = nif(
            [
                ("NiBSAnimationNode", node_with("Lantern", [1], flags=AUTOPLAY_FLAGS)),
                ("NiNode", node_with("Swing", [2], controller=4)),
                ("NiTriShape", glass),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2), (0, 2, 3)])),
                ("NiKeyframeController", controller(5)),
                ("NiKeyframeData", keyframes(translations=SWING)),
            ]
        )
        model = self.build(moved)
        self.assertGreater(model.center[0], 900.0)
        self.assertLess(model.radius, 200.0)
        for clock in (0.0, 0.5, 1.0, 1.5):
            for p in posed(model, clock).values():
                self.assertGreater(p[0], 900.0)  # drawn out there
                self.assertLessEqual(math.dist(p, model.center), model.radius + 1e-3)

    def test_an_unanimated_model_has_no_animation(self):
        model = self.build(lantern(root_flags=0x0C))
        self.assertIsNone(model.skin)
        self.assertEqual(model.animation, [])

    def test_a_skinned_model_with_an_animated_bone(self):
        """A skin (vertices 0 and 1 on bone A, 2 and 3 on B) under an
        AutoPlay root, with bone B slid 100 along x and back: still skinned
        (its actors wait), and B's vertices move with it."""
        skin_data = f32(*IDENTITY) + f32(0, 0, 0) + f32(1.0) + u32(2) + i32(-1)
        skin_data += skin_bone([(0, 1.0), (1, 1.0)]) + skin_bone([(2, 1.0), (3, 1.0)], (-100, 0, 0))
        data = nif(
            [
                ("NiBSAnimationNode", node_with("Root", [1, 3], flags=AUTOPLAY_FLAGS)),
                ("NiNode", node_with("Bone A", [2])),
                ("NiNode", node_with("Bone B", controller=7, translation=(100, 0, 0))),
                ("NiTriShape", shape("Skin", 4, skin=5)),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2), (0, 2, 3)])),
                ("NiSkinInstance", i32(6) + i32(0) + links(1, 2)),
                ("NiSkinData", skin_data),
                ("NiKeyframeController", controller(8)),
                (
                    "NiKeyframeData",
                    keyframes(
                        translations=(
                            1,
                            [
                                (0.0, 100.0, 0.0, 0.0),
                                (1.0, 200.0, 0.0, 0.0),
                                (2.0, 100.0, 0.0, 0.0),
                            ],
                        )
                    ),
                ),
            ]
        )
        flat = flatten_model(read_nif(data))
        self.assertTrue(flat.skinned)
        out = write_gmd(build_model(flat))
        self.assertEqual(int.from_bytes(out[4:6], "big"), 4)
        self.assertTrue(model_skinned(out))
        model = read_gmd(out)
        self.assertEqual([model.skin["bones"][b]["name"] for b, _t in model.animation], ["Bone B"])
        swung = posed(model, 1.0)
        for i in range(4):
            moved = QUAD[i][0] + (100.0 if i >= 2 else 0.0)
            self.assertAlmostEqual(swung[i][0], moved, delta=0.01)

    def test_a_damaged_animation_section_is_reported(self):
        data = write_gmd(build_model(flatten_model(read_nif(lantern()))))
        anim_at = GMD_HEADER.unpack_from(data)[22]
        for offset, value in ((4, 1 << 30), (8, 1 << 30), (12, 1 << 20)):
            bad = bytearray(data)
            struct.pack_into(">I", bad, anim_at + offset, value)
            with self.assertRaises(MeshError):
                read_gmd(bytes(bad))
        bad = bytearray(data)
        struct.pack_into(">H", bad, anim_at + 16, 99)  # a bone that isn't listed
        with self.assertRaises(MeshError):
            read_gmd(bytes(bad))
        bad = bytearray(data)
        bad[anim_at + 18] = 6  # a mode that isn't known
        with self.assertRaises(MeshError):
            read_gmd(bytes(bad))


class SectionTest(unittest.TestCase):
    def test_round_trip(self):
        t = track(
            mode=anim.MODE_REVERSE,
            rotation=anim.Channel(anim.CONSTANT, [(0.0, 1.0, 0.0, 0.0, 0.0)]),
            translation=anim.Channel(anim.HERMITE, [(0.0, 1, 2, 3, 0, 0, 0, 0, 0, 0)]),
            scale=anim.Channel(anim.LINEAR, [(0.0, 1.0), (1.0, 2.0)]),
        )
        data = anim.pack_anim([(3, t)])
        self.assertEqual(len(data) % 32, 0)
        [(bone, back)] = anim.unpack_anim(data)
        self.assertEqual(bone, 3)
        self.assertEqual(back, t)

    def test_keys_past_the_pool_are_refused(self):
        t = track(scale=anim.Channel(anim.LINEAR, [(0.0, 1.0), (1.0, 2.0)]))
        data = bytearray(anim.pack_anim([(0, t)]))
        struct.pack_into(">H", data, 16 + 4 + 16 + 36 + 12 + 4 + 16, 3)  # scale: 3 keys
        with self.assertRaises(ValueError):
            anim.unpack_anim(bytes(data))


if __name__ == "__main__":
    unittest.main()

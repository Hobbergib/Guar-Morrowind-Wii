"""Tests for where the first-person eye goes (firstperson.py)."""

import math
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from esm import ContentFile, Header  # noqa: E402
from firstperson import (  # noqa: E402
    PlayerBody,
    Track,
    eye_line,
    first_person_eye,
    interp,
    interp_quat,
    player_body,
    pose,
    read_animation,
    skeleton_files,
    xyz_matrix,
)
from loadorder import merge  # noqa: E402
from nif import read_nif  # noqa: E402
from test_loadorder import named, sub  # noqa: E402
from test_mesh import placed_node  # noqa: E402
from test_nif import IDENTITY, f32, i32, nif, object_net, string, u16, u32  # noqa: E402


def skeleton_nif(neck_z=50.0, head=(0.0, 3.0, 10.0), bip01=(0.0, 0.0, 50.0), eye_name="Head"):
    """A first-person skeleton: Bip01 (at bip01), its Bip01 Neck (neck_z up
    from it), and the eye node (at head from the neck)."""
    return nif(
        [
            ("NiNode", placed_node("1st", [1])),
            ("NiNode", placed_node("Bip01", [2], translation=bip01)),
            ("NiNode", placed_node("Bip01 Neck", [3], translation=(0, 0, neck_z))),
            ("NiNode", placed_node(eye_name, [], translation=head)),
        ]
    )


def key_map(kind, keys):
    """A key map: an interpolation type and (time, values...) keys."""
    if not keys:
        return u32(0)
    return u32(len(keys)) + u32(kind) + b"".join(f32(*k) for k in keys)


def keyframe_data(rotations=(), translations=(), scales=(), kind=1):
    return key_map(kind, rotations) + key_map(kind, translations) + key_map(kind, scales)


def kf_nif(text_keys, tracks, stop=2.0):
    """A .kf: text keys [(time, text)] and tracks [(bone, NiKeyframeData)],
    each controller's range 0 to stop."""
    n = len(tracks)
    records = [
        ("NiSequenceStreamHelper", object_net("seq", extra=1, controller=n + 2 if n else -1))
    ]
    text = u32(len(text_keys)) + b"".join(f32(t) + string(s) for t, s in text_keys)
    records.append(("NiTextKeyExtraData", i32(2 if n else -1) + u32(0) + text))
    for i, (bone, _data) in enumerate(tracks):
        nxt = 3 + i if i + 1 < n else -1
        records.append(("NiStringExtraData", i32(nxt) + u32(len(bone) + 4) + string(bone)))
    for i, (_bone, _data) in enumerate(tracks):
        nxt = n + 3 + i if i + 1 < n else -1
        body = i32(nxt) + u16(8) + f32(1, 0, 0, stop) + i32(-1) + i32(2 * n + 2 + i)
        records.append(("NiKeyframeController", body))
    for _bone, data in tracks:
        records.append(("NiKeyframeData", data))
    return nif(records)


IDLE_KEYS = [
    (0.0, "Idle: Start"),
    (2.0, "Idle: Stop\r\nWalkForward: Start"),
    (3.0, "WalkForward: Stop"),
]


class FakeVfs:
    """Files by name, either slash and any case, as vfs.Vfs finds them."""

    def __init__(self, files):
        self.files = {self.key(k): v for k, v in files.items()}

    @staticmethod
    def key(name):
        return name.replace("\\", "/").lower()

    def read(self, name):
        try:
            return self.files[self.key(name)]
        except KeyError:
            raise KeyError(name) from None


def player_world(race_height=(1.1, 0.9), female=False, beast=False):
    radt = bytes(120) + struct.pack("<4fi", *race_height, 1.0, 1.0, 1 | (2 if beast else 0))
    npc = named(
        "NPC_", "player", sub("RNAM", b"Test Race\0"), sub("FLAG", struct.pack("<i", female))
    )
    race = named("RACE", "Test Race", sub("RADT", radt))
    return merge([ContentFile(Path("Test.esm"), Header(), [race, npc])])


class KeysTest(unittest.TestCase):
    def test_linear_constant_and_ends(self):
        linear = {"interpolation": 1, "keys": [(0.0, 0.0), (2.0, 10.0)]}
        self.assertAlmostEqual(interp(linear, 0.5, 1)[0], 2.5)
        self.assertEqual(interp(linear, -1.0, 1), [0.0])  # before: the first
        self.assertEqual(interp(linear, 5.0, 1), [10.0])  # after: the last
        constant = {"interpolation": 5, "keys": [(0.0, 0.0), (2.0, 10.0)]}
        self.assertEqual(interp(constant, 0.9, 1), [0.0])
        self.assertEqual(interp(constant, 1.1, 1), [10.0])
        self.assertIsNone(interp({"interpolation": 0, "keys": []}, 1.0, 1))

    def test_quadratic_is_hermite_with_the_file_tangents(self):
        keys = {"interpolation": 2, "keys": [(0.0, 0.0, 0.0, 4.0), (1.0, 1.0, 4.0, 0.0)]}
        # f(0.5) = 0 * 0.5 + 1 * 0.5 + 4 * 0.125 + 4 * -0.125
        self.assertAlmostEqual(interp(keys, 0.5, 1)[0], 0.5)
        keys["keys"][0] = (0.0, 0.0, 0.0, 8.0)
        self.assertAlmostEqual(interp(keys, 0.5, 1)[0], 1.0)

    def test_tcb_with_zero_parameters_is_catmull_rom(self):
        keys = {
            "interpolation": 3,
            "keys": [(0.0, 0, 0, 0, 0), (1.0, 1, 0, 0, 0), (2.0, 4, 0, 0, 0)],
        }
        # Key 1's tangents: (1 * 1 + 3 * 1) * 0.5 either side; key 0's out: 1.
        self.assertAlmostEqual(interp(keys, 0.5, 1)[0], 0.5 + 0.125 - 0.25)
        self.assertAlmostEqual(interp(keys, 1.0, 1)[0], 1.0)

    def test_slerp_halfway(self):
        half = math.sqrt(0.5)
        keys = {"interpolation": 1, "keys": [(0.0, 1, 0, 0, 0), (1.0, half, 0, 0, half)]}
        w, x, y, z = interp_quat(keys, 0.5)
        self.assertAlmostEqual(w, math.cos(math.pi / 8))
        self.assertAlmostEqual(z, math.sin(math.pi / 8))

    def test_xyz_angles_in_order(self):
        class Data:
            axis_order = 0  # XYZ: x first, then y, then z
            xyz_rotations = [
                {"interpolation": 1, "keys": [(0.0, math.pi / 2)]},
                {"interpolation": 0, "keys": []},
                {"interpolation": 1, "keys": [(0.0, math.pi / 2)]},
            ]

        r = xyz_matrix(Data, 0.0)
        # (0, 1, 0): x turns it to (0, 0, 1); z leaves that.
        v = (r[1], r[4], r[7])
        for got, want in zip(v, (0, 0, 1)):
            self.assertAlmostEqual(got, want)

    def test_time_functions(self):
        cycle = Track(None, start=0.0, stop=2.0, extrapolation=0)
        self.assertAlmostEqual(cycle.time(2.5), 0.5)
        reverse = Track(None, start=0.0, stop=2.0, extrapolation=2)
        self.assertAlmostEqual(reverse.time(2.5), 1.5)
        constant = Track(None, start=0.0, stop=2.0, extrapolation=4)
        self.assertAlmostEqual(constant.time(2.5), 2.0)
        self.assertAlmostEqual(Track(None, 2.0, 1.0, 0.0, 10.0).time(1.0), 3.0)


class AnimationTest(unittest.TestCase):
    def test_tracks_and_text_keys(self):
        data = kf_nif(IDLE_KEYS, [("Bip01", keyframe_data(translations=[(0, 5, 7, 60)]))])
        anim = read_animation(read_nif(data))
        self.assertEqual(anim.group("idle"), (0.0, 2.0))
        self.assertEqual(anim.group("walkforward"), (2.0, 3.0))  # a key of two lines
        self.assertIsNone(anim.group("runforward"))
        self.assertEqual(list(anim.tracks), ["bip01"])

    def test_a_kf_without_tracks_is_skipped(self):
        self.assertIsNone(read_animation(read_nif(kf_nif(IDLE_KEYS, []))))

    def test_pose_takes_the_accumulation_root_sideways_out(self):
        skeleton = read_nif(skeleton_nif())
        anim = read_animation(
            read_nif(kf_nif(IDLE_KEYS, [("Bip01", keyframe_data(translations=[(0, 5, 7, 60)]))]))
        )
        nodes = pose(skeleton, anim, 0.0)
        self.assertEqual(nodes["bip01 neck"].translation, (0.0, 0.0, 110.0))
        self.assertEqual(nodes["head"].translation, (0.0, 3.0, 120.0))
        still = pose(skeleton, None, 0.0)  # as the file has it
        self.assertEqual(still["head"].translation, (0.0, 3.0, 110.0))

    def test_a_turned_neck_carries_the_head(self):
        c = math.sqrt(0.5)  # 90 degrees about x: forward turns up
        anim = read_animation(
            read_nif(
                kf_nif(IDLE_KEYS, [("Bip01 Neck", keyframe_data(rotations=[(0, c, c, 0, 0)]))])
            )
        )
        head = pose(read_nif(skeleton_nif()), anim, 0.0)["head"].translation
        for got, want in zip(head, (0.0, -10.0, 103.0)):
            self.assertAlmostEqual(got, want, places=4)


class EyeTest(unittest.TestCase):
    def files(
        self, skeleton="meshes/xbase_anim.1st.nif", kf="meshes/xbase_anim.1st.kf", z=(60, 64)
    ):
        track = keyframe_data(translations=[(0, 5, 7, z[0]), (2, 5, 7, z[1])])
        return {skeleton: skeleton_nif(), kf: kf_nif(IDLE_KEYS, [("Bip01", track)])}

    def test_the_head_at_the_start_of_idle(self):
        eye = first_person_eye(FakeVfs(self.files()), None)
        self.assertEqual(eye.neck, (0.0, 0.0, 110.0))
        self.assertEqual(eye.head, (0.0, 3.0, 120.0))
        self.assertEqual(eye.node, "head")
        self.assertEqual(eye.animation, "meshes\\xbase_anim.1st.kf")
        low, high = eye.idle_range
        self.assertAlmostEqual(low, 120.0)
        self.assertAlmostEqual(high, 124.0)
        self.assertEqual(eye_line(eye), "eye 0.000 0.000 110.000 0.000 3.000 120.000")

    def test_scaled_by_the_race_height(self):
        eye = first_person_eye(FakeVfs(self.files()), player_world())
        self.assertAlmostEqual(eye.neck[2], 121.0, places=4)
        self.assertAlmostEqual(eye.head[1], 3.3, places=4)
        self.assertAlmostEqual(eye.head[2], 132.0, places=4)

    def test_a_camera_node_comes_first(self):
        files = self.files()
        files["meshes/xbase_anim.1st.nif"] = skeleton_nif(eye_name="Camera")
        self.assertEqual(first_person_eye(FakeVfs(files), None).node, "camera")

    def test_a_womans_skeleton_and_her_own_idle(self):
        body = player_body(player_world(female=True))
        self.assertTrue(body.female)
        self.assertAlmostEqual(body.height, 0.9, places=6)
        skeleton, sources = skeleton_files(body)
        self.assertEqual(skeleton, "meshes\\base_anim_female.1st.nif")
        self.assertEqual(sources, ["meshes\\xbase_anim.1st.kf", "meshes\\base_anim_female.1st.kf"])
        files = self.files(skeleton="meshes/base_anim_female.1st.nif")
        files.update(
            self.files(
                "meshes/base_anim_female.1st.nif", "meshes/base_anim_female.1st.kf", (40, 40)
            )
        )
        eye = first_person_eye(FakeVfs(files), player_world(female=True))
        self.assertEqual(eye.animation, "meshes\\base_anim_female.1st.kf")  # added last
        self.assertAlmostEqual(eye.head[2], 100.0 * 0.9, places=4)

    def test_beast_races(self):
        self.assertEqual(
            skeleton_files(PlayerBody(beast=True, female=True))[0], "meshes\\base_animkna.1st.nif"
        )

    def test_without_an_idle_the_skeleton_as_it_is(self):
        files = {"meshes/xbase_anim.1st.nif": skeleton_nif()}
        eye = first_person_eye(FakeVfs(files), None)
        self.assertEqual(eye.head, (0.0, 3.0, 110.0))
        self.assertEqual(eye.animation, "")
        self.assertIsNone(eye.idle_range)

    def test_an_eye_not_under_the_neck_doesnt_turn(self):
        # The eye hangs off Bip01, beside the neck: the neck doesn't carry it.
        skeleton = nif(
            [
                ("NiNode", placed_node("1st", [1])),
                ("NiNode", placed_node("Bip01", [2, 3], translation=(0, 0, 50))),
                ("NiNode", placed_node("Bip01 Neck", [], translation=(0, 0, 50))),
                ("NiNode", placed_node("Head", [], translation=(0, 3, 60))),
            ]
        )
        eye = first_person_eye(FakeVfs({"meshes/xbase_anim.1st.nif": skeleton}), None)
        self.assertEqual(eye.head, (0.0, 3.0, 110.0))
        self.assertEqual(eye.neck, eye.head)

    def test_only_keyframe_data_makes_a_track(self):
        data = kf_nif(IDLE_KEYS, [("Bip01", keyframe_data(translations=[(0, 5, 7, 60)]))])
        model = read_nif(data)
        model.records[-1].type = "NiFloatData"  # what a damaged file might point at
        self.assertIsNone(read_animation(model))  # no tracks left: skipped, as OpenMW

    def test_key_times_and_tangents_are_worked_out_once(self):
        keys = {"interpolation": 3, "keys": [(float(t), t * t, 0, 0, 0) for t in range(2000)]}
        self.assertAlmostEqual(interp(keys, 1000.0, 1)[0], 1000000.0)
        times, tangents = keys["_times"], keys["_tangents"]
        self.assertAlmostEqual(interp(keys, 999.5, 1)[0], 999000.25, places=1)
        self.assertIs(keys["_times"], times)  # kept, not built again
        self.assertIs(keys["_tangents"], tangents)

    def test_nothing_without_a_skeleton_or_an_eye(self):
        self.assertIsNone(first_person_eye(FakeVfs({}), None))
        files = {"meshes/xbase_anim.1st.nif": skeleton_nif(eye_name="Nose")}
        self.assertIsNone(first_person_eye(FakeVfs(files), None))
        self.assertIsNone(eye_line(None))

    def test_identity_is_the_helpers(self):
        self.assertEqual(len(IDENTITY), 9)


if __name__ == "__main__":
    unittest.main()

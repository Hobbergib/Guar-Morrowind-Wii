"""Tests for skin.py and skinned models in mesh.py: the Wii's matrix
palette, checked against OpenMW's skinning math."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import skin  # noqa: E402
from mesh import ATTR_MATRIX, build_model, flatten_model, read_gmd, write_gmd  # noqa: E402
from nif import read_nif  # noqa: E402
from test_nif import (  # noqa: E402
    IDENTITY,
    QUAD,
    av_object,
    f32,
    i32,
    links,
    nif,
    node,
    shape,
    tri_shape_data,
    u16,
    u32,
)


def bone_node(name, children=(), translation=(0, 0, 0)):
    return av_object(name, translation=translation) + links(*children) + links()


def skin_bone(weights, translation=(0, 0, 0)):
    """An NiSkinData bone: skin-to-bone transform, bound sphere, weights."""
    out = f32(*IDENTITY) + f32(*translation) + f32(1.0) + f32(0, 0, 0, 100)
    out += u16(len(weights)) + b"".join(u16(v) + f32(w) for v, w in weights)
    return out


def two_bone_model(weights_a, weights_b, vertices=QUAD, triangles=((0, 1, 2), (0, 2, 3))):
    """Bone A at the origin, bone B at x 100 under it; the skin bound where
    they stand (B's skin-to-bone moves back by 100), so at rest every
    vertex stays where it is."""
    skin_data = f32(*IDENTITY) + f32(0, 0, 0) + f32(1.0) + u32(2) + i32(-1)
    skin_data += skin_bone(weights_a) + skin_bone(weights_b, (-100, 0, 0))
    return nif(
        [
            ("NiNode", node("Root", children=[1, 3])),
            ("NiNode", bone_node("Bone A", children=[2])),
            ("NiNode", bone_node("Bone B", translation=(100, 0, 0))),
            ("NiTriShape", shape("Skin", 4, skin=5)),
            ("NiTriShapeData", tri_shape_data(vertices, list(triangles))),
            ("NiSkinInstance", i32(6) + i32(0) + links(1, 2)),
            ("NiSkinData", skin_data),
        ]
    )


def posed_positions(model, data):
    """Every corner of the skinned batches as the Wii draws it."""
    envelopes = skin.envelope_matrices(data)
    out = {}
    for batch in model.batches:
        if not batch.attributes & ATTR_MATRIX:
            continue
        for corner in batch.indices:
            q = model.positions[corner[1]]
            p = tuple(model.center[k] + q[k] * model.scale for k in range(3))
            out[corner[1]] = skin.apply(envelopes[batch.palette[corner[0] // 3]], p)
    return out


class QuantizeTest(unittest.TestCase):
    def test_eighths_the_strongest_four(self):
        self.assertEqual(
            skin.quantize([(0, 0.7), (1, 0.2), (2, 0.06), (3, 0.03), (4, 0.01)]), ((0, 6), (1, 2))
        )
        self.assertEqual(skin.quantize([(2, 0.5), (1, 0.5)]), ((1, 4), (2, 4)))
        self.assertEqual(skin.quantize([(5, 0.3)]), ((5, 8),))  # renormalized

    def test_always_summing_to_one(self):
        for weights in ([(0, 0.34), (1, 0.33), (2, 0.33)], [(0, 0.45), (1, 0.45), (2, 0.1)]):
            self.assertEqual(sum(s for _, s in skin.quantize(weights)), skin.WEIGHT_STEPS)

    def test_no_weights(self):
        self.assertEqual(skin.quantize([]), ())


class GroupTest(unittest.TestCase):
    def test_at_most_ten_envelopes_a_group(self):
        triangles = [(i, i + 1, i + 2) for i in range(40)]
        groups = skin.group_triangles(triangles)
        self.assertEqual(sorted(t for g in groups for t in g), list(range(40)))
        for g in groups:
            self.assertLessEqual(len({e for t in g for e in triangles[t]}), 10)

    def test_shared_envelopes_go_together(self):
        # alternating between two far-apart sets: grouping by what's shared
        # needs two groups, taking triangles in order would need many more
        a = [(0, 1, 2), (3, 4, 5), (6, 7, 8)]
        b = [(10, 11, 12), (13, 14, 15), (16, 17, 18)]
        triangles = [t for pair in zip(a, b) for t in pair]
        self.assertEqual(len(skin.group_triangles(triangles)), 2)


class SkinnedModelTest(unittest.TestCase):
    def build(self, data):
        flat = flatten_model(read_nif(data))
        model = build_model(flat)
        return read_gmd(write_gmd(model))

    def test_at_rest_it_stays_put(self):
        model = self.build(two_bone_model([(0, 1.0), (1, 0.5)], [(1, 0.5), (2, 1.0), (3, 1.0)]))
        self.assertEqual(len(model.batches), 1)
        self.assertTrue(model.batches[0].attributes & ATTR_MATRIX)
        names = [b["name"] for b in model.skin["bones"]]
        self.assertEqual(names, ["Root", "Bone A", "Bone B"])  # ancestors first
        self.assertEqual([b["parent"] for b in model.skin["bones"]], [-1, 0, 1])
        for position, expected in zip(sorted(posed_positions(model, model.skin).items()), QUAD):
            for k in range(3):
                self.assertAlmostEqual(position[1][k], expected[k], delta=0.01)

    def test_a_moved_bone_moves_its_vertices_by_their_weights(self):
        model = self.build(two_bone_model([(0, 1.0), (1, 0.5)], [(1, 0.5), (2, 1.0), (3, 1.0)]))
        data = model.skin
        rest = posed_positions(model, data)
        data["bones"][2]["local"][11] += 10.0  # bone B up by 10
        moved = posed_positions(model, data)
        rises = sorted(round(moved[i][2] - rest[i][2], 3) for i in rest)
        self.assertEqual(rises, [0.0, 5.0, 10.0, 10.0])  # weights 0, 1/2, 1, 1

    def test_slots_and_palettes(self):
        # a strip of quads, each vertex its own mix of the two bones: with
        # weights in 64ths (eighths allow only nine mixes of two), more
        # than ten envelopes
        from unittest import mock

        with mock.patch.object(skin, "WEIGHT_STEPS", 64):
            self.check_slots_and_palettes()

    def check_slots_and_palettes(self):
        n = 14
        vertices = [(float(x), float(y), 0.0) for x in range(n) for y in (0, 1)]
        triangles = []
        for x in range(n - 1):
            a, b, c, d = 2 * x, 2 * x + 1, 2 * x + 3, 2 * x + 2
            triangles += [(a, d, c), (a, c, b)]
        weights_a = [(v, (v + 1) / (2 * n + 1)) for v in range(2 * n)]
        weights_b = [(v, 1 - (v + 1) / (2 * n + 1)) for v in range(2 * n)]
        model = self.build(two_bone_model(weights_a, weights_b, vertices, triangles))
        self.assertGreater(len(model.batches), 1)
        for batch in model.batches:
            self.assertLessEqual(len(batch.palette), 10)
            slots = {corner[0] for corner in batch.indices}
            self.assertTrue(all(s % 3 == 0 and s // 3 < len(batch.palette) for s in slots))
        self.assertEqual(sum(b.triangle_count for b in model.batches), len(triangles))

    def test_past_the_wiis_limits_is_refused(self):
        from unittest import mock

        from mesh import MeshError

        data = two_bone_model([(0, 1.0)], [(1, 1.0)])
        with mock.patch.object(skin, "MAX_BONES", 2), self.assertRaises(MeshError) as caught:
            build_model(flatten_model(read_nif(data)))  # 3 bones: Root, Bone A, Bone B
        self.assertIn("too many bones", str(caught.exception))

    def test_a_skin_that_doesnt_read_is_left_out(self):
        nif = read_nif(two_bone_model([(0, 1.0)], [(1, 1.0)]))
        shape = next(r for r in nif.records if r.type == "NiTriShape")
        shape.skin = len(nif.records) + 5  # a link past the file's end
        flat = flatten_model(nif)
        self.assertEqual(flat.skipped, {"skinned, with a skin that doesn't read": 1})

    def test_a_node_that_is_its_own_ancestor(self):
        with self.assertRaises(ValueError):
            skin.SkinBones({4: 7, 7: 4}).add(None, 4, None)
        nif = read_nif(two_bone_model([(0, 1.0)], [(1, 1.0)]))
        bone = next(r for r in nif.records if r.name == "Bone A")
        bone.children = list(bone.children) + [bone.index]  # lists itself
        root = nif.get(nif.roots[0])
        root.children = [c for c in root.children if c != bone.index]  # its only parent now
        flat = flatten_model(nif)
        self.assertEqual(flat.skipped.get("skinned, with a skin that doesn't read"), 1)

    def test_a_damaged_skin_section_is_reported(self):
        from mesh import GMD_HEADER, MeshError

        data = bytearray(write_gmd(build_model(flatten_model(read_nif(two_bone_model(
            [(0, 1.0)], [(1, 1.0)]
        ))))))  # fmt: skip
        skin_at = GMD_HEADER.unpack_from(data)[20]
        bad = bytearray(data)
        bad[skin_at + 8 : skin_at + 12] = (1 << 30).to_bytes(4, "big")  # bones far away
        with self.assertRaises(MeshError):
            read_gmd(bytes(bad))
        bad = bytearray(data)
        bad[skin_at + 2 : skin_at + 4] = (0).to_bytes(2, "big")  # no bindings, still used
        with self.assertRaises(MeshError):
            read_gmd(bytes(bad))

    def test_unskinned_models_keep_version_2(self):
        from test_nif import barrel

        data = write_gmd(build_model(flatten_model(read_nif(barrel()))))
        self.assertEqual(int.from_bytes(data[4:6], "big"), 2)
        skinned = write_gmd(
            build_model(flatten_model(read_nif(two_bone_model([(0, 1.0)], [(1, 1.0)]))))
        )
        self.assertEqual(int.from_bytes(skinned[4:6], "big"), 3)


if __name__ == "__main__":
    unittest.main()

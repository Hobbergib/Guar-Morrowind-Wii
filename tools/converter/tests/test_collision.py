"""Tests for the collision the converter puts in each model (collision.py)."""

import math
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import bvhorder  # noqa: E402
from collision import (  # noqa: E402
    LEAF_TRIANGLES,
    actor_box,
    actors_list,
    attach_collision,
    collision_mesh,
    collision_section,
    movement_gmsts,
    read_collision_section,
)
from mesh import GMD_HEADER, build_model, flatten_model, read_gmd, write_gmd  # noqa: E402
from nif import read_nif  # noqa: E402
from test_mesh import placed_node  # noqa: E402
from test_nif import (  # noqa: E402
    IDENTITY,
    QUAD,
    boolean,
    f32,
    i32,
    links,
    nif,
    node,
    object_net,
    shape,
    string,
    tri_shape_data,
    u16,
    u32,
)


def root_with_extra(children, extra):
    out = object_net("Root", extra=extra) + u16(0x0C) + f32(0, 0, 0) + f32(*IDENTITY)
    out += f32(1) + f32(0, 0, 0) + links() + boolean(False)
    return out + links(*children) + links()


def string_extra(text):
    return i32(-1) + u32(len(text) + 4) + string(text)


def switch_node(name, children, initial=0):
    return node(name, children=children) + u32(initial)


class RulesTest(unittest.TestCase):
    def test_without_root_collision_node_everything_collides(self):
        data = nif(
            [
                ("NiNode", node("Root", children=[1, 3])),
                ("NiTriShape", shape("Tri A", 2)),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2), (0, 2, 3)])),
                # Hidden and shadow shapes aren't drawn, but OpenMW collides with them.
                ("NiNode", placed_node("Hidden", [4], translation=(0, 0, 100), flags=0x0D)),
                ("NiTriShape", shape("Tri Shadow", 2)),
            ]
        )
        mesh = collision_mesh(read_nif(data))
        self.assertEqual(len(mesh.triangles), 4)
        self.assertIn((0.0, 0.0, 100.0), [tuple(v) for v in mesh.vertices])  # moved by its node

    def test_root_collision_node_replaces_the_drawn_shapes(self):
        data = nif(
            [
                ("NiNode", node("Root", children=[1, 3])),
                ("NiTriShape", shape("Tri Visible", 2)),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2), (0, 2, 3)])),
                ("RootCollisionNode", node(children=[4])),
                ("NiTriShape", shape("Box", 5)),
                ("NiTriShapeData", tri_shape_data([(0, 0, 0), (9, 0, 0), (0, 9, 0)], [(0, 1, 2)])),
            ]
        )
        parsed = read_nif(data)
        mesh = collision_mesh(parsed)
        self.assertEqual(len(mesh.triangles), 1)
        self.assertIn((9.0, 0.0, 0.0), mesh.vertices)
        # Drawing is the other way round.
        self.assertEqual([s.shape.name for s in flatten_model(parsed).shapes], ["Tri Visible"])

    def test_empty_root_collision_node_is_camera_only(self):
        data = nif(
            [
                ("NiNode", node("Root", children=[1, 3])),
                ("NiTriShape", shape("Tri A", 2)),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2)])),
                ("RootCollisionNode", node()),
            ]
        )
        mesh = collision_mesh(read_nif(data))
        self.assertEqual(mesh.triangles, [])
        self.assertIn("camera only", mesh.why_none)

    def test_nc_marker_means_no_collision(self):
        for text in ("NC", "nc", "NCC", "NCO"):
            data = nif(
                [
                    ("NiNode", root_with_extra([1], 3)),
                    ("NiTriShape", shape("Tri A", 2)),
                    ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2)])),
                    ("NiStringExtraData", string_extra(text)),
                ]
            )
            mesh = collision_mesh(read_nif(data))
            self.assertEqual(mesh.triangles, [], text)
            self.assertIn("NC", mesh.why_none)

    def test_editor_markers_left_out_in_marked_models(self):
        def model(marked):
            return nif(
                [
                    ("NiNode", root_with_extra([1, 3], 4 if marked else -1)),
                    ("NiTriShape", shape("Tri EditorMarker", 2)),
                    ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2)])),
                    ("NiTriShape", shape("Tri A", 2)),
                    ("NiStringExtraData", string_extra("MRK")),
                ]
            )

        self.assertEqual(len(collision_mesh(read_nif(model(True))).triangles), 1)
        self.assertEqual(len(collision_mesh(read_nif(model(False))).triangles), 2)

    def test_switch_nodes_collide_with_their_first_child(self):
        data = nif(
            [
                ("NiNode", node("Root", children=[1])),
                ("NiSwitchNode", switch_node("Switch", [2, 4], initial=1)),
                ("NiTriShape", shape("First", 3)),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2)])),
                ("NiTriShape", shape("Second", 5)),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2), (0, 2, 3)])),
            ]
        )
        self.assertEqual(len(collision_mesh(read_nif(data)).triangles), 1)

    def test_avoid_nodes_left_out(self):
        data = nif(
            [
                ("NiNode", node("Root", children=[1, 3])),
                ("NiTriShape", shape("Tri A", 2)),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2)])),
                ("AvoidNode", node("Avoid", children=[4])),
                ("NiTriShape", shape("Tri B", 2)),
            ]
        )
        self.assertEqual(len(collision_mesh(read_nif(data)).triangles), 1)


def grid_mesh(n):
    """A bumpy grid of n x n quads, 10 units apart: 2 n^2 triangles."""
    verts = [(x * 10.0, y * 10.0, math.sin(x) * 3.0) for y in range(n + 1) for x in range(n + 1)]
    tris = []
    for y in range(n):
        for x in range(n):
            a = y * (n + 1) + x
            tris += [(a, a + 1, a + n + 2), (a, a + n + 2, a + n + 1)]
    return verts, tris


class SectionTest(unittest.TestCase):
    def mesh(self, n):
        verts, tris = grid_mesh(n)
        data = nif(
            [
                ("NiNode", node("Root", children=[1])),
                ("NiTriShape", shape("Ground", 2)),
                ("NiTriShapeData", tri_shape_data(verts, tris, uv_sets=0)),
            ]
        )
        return collision_mesh(read_nif(data))

    def test_round_trip_within_a_step(self):
        mesh = self.mesh(4)
        section = collision_section(mesh)
        got = read_collision_section(section, 0)
        self.assertEqual(len(got["triangles"]), 32)
        step = got["scale"]
        for t in got["triangles"]:
            for i in t:
                v = got["vertices"][i]
                nearest = min(math.dist(v, p) for p in mesh.vertices)
                self.assertLessEqual(nearest, step)
        center, radius = got["sphere"]
        for v in got["vertices"]:
            self.assertLessEqual(math.dist(v, center), radius + 1e-3)

    def test_tree_covers_every_triangle_once(self):
        section = collision_section(self.mesh(12))  # 288 triangles
        got = read_collision_section(section, 0)
        nodes, tris = got["nodes"], got["triangles"]

        def visit(i):
            lo, hi, a, b = nodes[i][0:3], nodes[i][3:6], nodes[i][6], nodes[i][7]
            if b:  # a leaf
                self.assertLessEqual(b, LEAF_TRIANGLES)
                return list(range(a, a + b))
            left = visit(i + 1)
            right = visit(a)
            for child in (i + 1, a):
                for k in range(3):
                    self.assertLessEqual(lo[k], nodes[child][k])
                    self.assertGreaterEqual(hi[k], nodes[child][3 + k])
            return left + right

        seen = visit(0)
        self.assertEqual(sorted(seen), list(range(len(tris))))
        self.assertGreater(len(nodes), 1)

    def test_triangles_in_bullets_order(self):
        verts, tris = grid_mesh(12)
        got = read_collision_section(collision_section(self.mesh(12)), 0)
        corners = [tuple(verts[i] for i in t) for t in tris]
        want = [corners[i] for i in bvhorder.leaves(bvhorder.bullet_tree(corners))]
        have = [tuple(got["vertices"][i] for i in t) for t in got["triangles"]]
        self.assertEqual(len(have), len(want))
        for a, b in zip(have, want):
            for p, q in zip(a, b):
                self.assertLess(math.dist(p, q), 0.1)

    def test_shapes_side_by_side(self):
        """Two shapes: each one's triangles together, in its own order."""
        far = [(x + 1000.0, y, z) for x, y, z in QUAD]
        data = nif(
            [
                ("NiNode", node("Root", children=[1, 3])),
                ("NiTriShape", shape("Near", 2)),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2), (0, 2, 3)])),
                ("NiTriShape", shape("Far", 4)),
                ("NiTriShapeData", tri_shape_data(far, [(0, 1, 2), (0, 2, 3)])),
            ]
        )
        mesh = collision_mesh(read_nif(data))
        self.assertEqual([sorted(bvhorder.leaves(s)) for s in mesh.shapes], [[0, 1], [2, 3]])
        got = read_collision_section(collision_section(mesh), 0)
        side = [got["vertices"][t[0]][0] > 500 for t in got["triangles"]]
        self.assertEqual(side, [False, False, True, True])

    def test_both_faces_of_a_triangle_count_once(self):
        data = nif(
            [
                ("NiNode", node("Root", children=[1])),
                ("NiTriShape", shape("Tri A", 2)),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2), (0, 2, 1), (0, 2, 3)])),
            ]
        )
        got = read_collision_section(collision_section(collision_mesh(read_nif(data))), 0)
        self.assertEqual(len(got["triangles"]), 2)

    def test_in_the_gmd(self):
        data = nif(
            [
                ("NiNode", node("Root", children=[1])),
                ("NiTriShape", shape("Tri A", 2)),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2), (0, 2, 3)])),
            ]
        )
        parsed = read_nif(data)
        model = build_model(flatten_model(parsed))
        stats = attach_collision(model, parsed)
        self.assertEqual(stats["triangles"], 2)
        gmd = write_gmd(model)
        fields = GMD_HEADER.unpack_from(gmd)
        self.assertEqual(fields[1], 2)  # version
        offset, size = fields[18], fields[19]
        self.assertEqual(offset % 32, 0)
        self.assertEqual(size, stats["bytes"])
        self.assertEqual(read_gmd(gmd).collision, model.collision)
        self.assertEqual(len(read_collision_section(gmd, offset)["triangles"]), 2)


class ActorBoxTest(unittest.TestCase):
    def box_bounds(self, extents, center=(0, 0, 66.5)):
        return u32(1) + f32(*center) + f32(*IDENTITY) + f32(*extents)

    def test_found_as_openmw_finds_it(self):
        data = nif(
            [
                ("NiNode", node("Bip01", children=[1])),
                ("NiNode", node("Bounding Box", bounds=self.box_bounds((29.27, 28.48, 66.5)))),
            ]
        )
        box = actor_box(read_nif(data))
        (hx, hy, hz), center = box
        self.assertAlmostEqual(hx, 29.27, places=4)
        self.assertAlmostEqual(hz, 66.5, places=4)
        self.assertEqual(actors_list(box), b"player 29.270 28.480 66.500\n")

    def test_not_a_usable_box(self):
        for bounds in (None, self.box_bounds((29.0, 0.0, 66.5))):
            data = nif(
                [
                    ("NiNode", node("Bip01", children=[1])),
                    ("NiNode", node("bounding box", bounds=bounds)),
                ]
            )
            self.assertIsNone(actor_box(read_nif(data)))

    def test_movement_gmsts(self):
        from esm import ContentFile, Header, Record, Subrecord, zstring
        from loadorder import merge

        gmst = Record(
            "GMST",
            0,
            [
                Subrecord("NAME", zstring("fJumpAcrobaticsBase")),
                Subrecord("FLTV", struct.pack("<f", 200.0)),
            ],
        )
        world = merge([ContentFile(Path("Mod.esm"), Header(), [gmst])])
        values = movement_gmsts(world)
        self.assertEqual(values["fJumpAcrobaticsBase"], 200.0)  # the mod's
        self.assertEqual(values["fMinWalkSpeed"], 100.0)  # Morrowind.esm's
        text = actors_list(None, {"fMinWalkSpeed": 100.0, "fBaseRunMultiplier": 1.75})
        self.assertEqual(text, b"gmst fMinWalkSpeed 100\ngmst fBaseRunMultiplier 1.75\n")


if __name__ == "__main__":
    unittest.main()

"""Tests for flattening NIF models and writing .gmd files."""

import contextlib
import io
import math
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import guarconv  # noqa: E402
from mesh import (  # noqa: E402
    ATTR_COLOR,
    ATTR_NORMAL,
    ATTR_UV,
    GMD_BATCH,
    GMD_HEADER_SIZE,
    GX_TRIANGLES,
    GX_TRIANGLESTRIP,
    GX_VTXFMT,
    RENDER_NO_DEPTH_WRITE,
    RENDER_TWO_SIDED,
    VERTEX_COLOR_AMBIENT_DIFFUSE,
    VERTEX_COLOR_NONE,
    MeshError,
    Transform,
    build_model,
    display_list,
    flatten_model,
    gmd_vertices_sent,
    node_position,
    read_gmd,
    shape_triangles,
    test_blended_cutouts,
    triangle_strips,
    uv_frac_for,
    write_gmd,
)
from nif import read_nif  # noqa: E402
from render import BACKGROUND, render  # noqa: E402
from test_nif import (  # noqa: E402
    IDENTITY,
    QUAD,
    alpha_property,
    av_object,
    barrel,
    boolean,
    f32,
    geometry_data,
    i32,
    links,
    material_property,
    nif,
    node,
    object_net,
    shape,
    string,
    tri_shape_data,
    tri_strips_data,
    u8,
    u16,
    u32,
)


def placed_node(name, children, translation=(0, 0, 0), rotation=IDENTITY, scale=1.0, flags=0x0C):
    out = object_net(name) + u16(flags) + f32(*translation) + f32(*rotation) + f32(scale)
    out += f32(0, 0, 0) + links() + boolean(False)
    return out + links(*children) + links()


def zbuffer_property(flags):
    return object_net() + u16(flags)


def stencil_property(draw_mode):
    return object_net() + u16(0) + u8(0) + u32(0) * 6 + u32(draw_mode)


def vertex_color_property(vertex_mode, lighting_mode):
    return object_net() + u16(0) + u32(vertex_mode) + u32(lighting_mode)


def one_shape(shape_name="Tri A", properties=(), extra_records=(), **data_kw):
    """Root node -> shape -> data; extra records start at index 3."""
    return nif(
        [
            ("NiNode", node("Root", children=[1])),
            ("NiTriShape", shape(shape_name, 2, properties=properties)),
            ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2), (0, 2, 3)], **data_kw)),
            *extra_records,
        ]
    )


class FlattenTest(unittest.TestCase):
    def test_root_transform_ignored_child_transforms_applied(self):
        rot90 = (0, -1, 0, 1, 0, 0, 0, 0, 1)  # 90 degrees about Z
        data = nif(
            [
                ("NiNode", placed_node("Root", [1], translation=(1000, 0, 0))),
                (
                    "NiNode",
                    placed_node("Child", [2], translation=(0, 0, 10), rotation=rot90, scale=2),
                ),
                ("NiTriShape", shape("Tri A", 3)),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2)])),
            ]
        )
        flat = flatten_model(read_nif(data))
        self.assertEqual(len(flat.shapes), 1)
        t = flat.shapes[0].transform
        # (1, 0, 0) -> rotated to (0, 1, 0), scaled by 2, raised by 10.
        self.assertEqual(t.apply((1, 0, 0)), (0, 2, 10))

    def test_bip01_root_keeps_its_transform(self):
        data = nif(
            [
                ("NiNode", placed_node("Bip01", [1], translation=(5, 0, 0))),
                ("NiTriShape", shape("Tri A", 2)),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2)])),
            ]
        )
        t = flatten_model(read_nif(data)).shapes[0].transform
        self.assertEqual(t.apply((0, 0, 0)), (5, 0, 0))

    def test_transform_composition(self):
        a = Transform((0, -1, 0, 1, 0, 0, 0, 0, 1), (1, 2, 3), 2.0)
        b = Transform(IDENTITY, (1, 0, 0), 3.0)
        p = (0.5, -1, 2)
        self.assertEqual(a.then(b).apply(p), a.apply(b.apply(p)))

    def test_collision_hidden_and_shadow_shapes_left_out(self):
        data = nif(
            [
                ("NiNode", node("Root", children=[1, 2, 4, 5, 6])),
                ("NiTriShape", shape("Tri Visible", 3)),
                ("RootCollisionNode", node(children=[7])),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2)])),
                ("NiNode", placed_node("Hidden", [8], flags=0x0D)),
                ("NiTriShape", shape("Tri Shadow 01", 3)),
                ("NiTriShape", shape("shadow", 3)),
                ("NiTriShape", shape("collision", 3)),
                ("NiTriShape", shape("Tri Hidden", 3)),
            ]
        )
        flat = flatten_model(read_nif(data))
        self.assertEqual([s.shape.name for s in flat.shapes], ["Tri Visible"])
        self.assertEqual(flat.skipped, {"hidden or collision": 2, "shadow": 2})

    def test_hidden_with_vis_controller_starts_hidden(self):
        vis_controller = i32(-1) + u16(0) + f32(1, 0, 0, 1) + i32(1) + i32(-1)
        hidden = object_net("Hidden", controller=4) + u16(0x0D) + f32(0, 0, 0) + f32(*IDENTITY)
        hidden += f32(1) + f32(0, 0, 0) + links() + boolean(False) + links(2) + links()
        data = nif(
            [
                ("NiNode", node("Root", children=[1])),
                ("NiNode", hidden),
                ("NiTriShape", shape("Tri A", 3)),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2)])),
                ("NiVisController", vis_controller),
            ]
        )
        flat = flatten_model(read_nif(data))
        self.assertEqual(flat.shapes, [])  # as OpenMW, until controllers are converted
        self.assertEqual(flat.skipped, {"animated visibility (not converted yet)": 1})

    def test_editor_markers_only_in_marked_models(self):
        def model(marked):
            root = object_net("Root", extra=3 if marked else -1) + u16(0x0C) + f32(0, 0, 0)
            root += f32(*IDENTITY) + f32(1) + f32(0, 0, 0) + links() + boolean(False)
            root += links(1) + links()
            return nif(
                [
                    ("NiNode", root),
                    ("NiTriShape", shape("Tri EditorMarker", 2)),
                    ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2)])),
                    ("NiStringExtraData", i32(-1) + u32(7) + string("MRK")),
                ]
            )

        self.assertEqual(flatten_model(read_nif(model(True))).skipped, {"editor marker": 1})
        self.assertEqual(len(flatten_model(read_nif(model(False))).shapes), 1)

    def test_skinned_and_particles_reported(self):
        particles = geometry_data(QUAD[:2], normals=False, uv_sets=0)
        particles += u16(2) + f32(0.5) + u16(1) + boolean(False)
        data = nif(
            [
                ("NiNode", node("Root", children=[1, 4])),
                ("NiTriShape", shape("body", 2, skin=3)),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2)])),
                ("NiSkinInstance", i32(-1) + i32(0) + links()),
                ("NiAutoNormalParticles", shape("p", 5)),
                ("NiAutoNormalParticlesData", particles),
            ]
        )
        flat = flatten_model(read_nif(data))
        self.assertEqual(flat.shapes, [])
        self.assertEqual(
            flat.skipped,
            {"skinned, with a skin that doesn't read": 1, "particles (not converted yet)": 1},
        )

    def test_strips_unrolled_with_alternating_winding(self):
        data = read_nif(
            nif(
                [
                    ("NiTriStrips", shape("s", 1)),
                    ("NiTriStripsData", tri_strips_data(QUAD, [[0, 1, 3, 2, 2]])),
                ]
            )
        ).records[1]
        # The last triangle (3, 2, 2) is degenerate and dropped.
        self.assertEqual(shape_triangles(data), [(0, 1, 3), (3, 1, 2)])

    def test_bad_triangle_index(self):
        data = read_nif(one_shape()).records[2]
        data.triangles = (0, 1, 9)
        with self.assertRaisesRegex(MeshError, "vertex 9 of 4"):
            shape_triangles(data)


def lod_node(name, children, levels):
    """An NiLODNode: a switch node (initial index 0), its center, and a
    (min, max) range per level."""
    out = node(name, children=children) + u32(0) + f32(0, 0, 0) + u32(len(levels))
    return out + b"".join(f32(lo, hi) for lo, hi in levels)


class LodTest(unittest.TestCase):
    """OpenMW shows one level at a time; Guar draws the one shown up close
    (the Optimization Patch's trees and lamps had both levels drawn)."""

    def shapes_drawn(self, levels):
        tri = [(0, 1, 2)]
        data = nif(
            [
                ("NiNode", node("Root", children=[1])),
                ("NiLODNode", lod_node("LOD", [2, 4], levels)),
                ("NiTriShape", shape("Near", 3)),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2), (0, 2, 3)])),
                ("NiTriShape", shape("Far", 5)),
                ("NiTriShapeData", tri_shape_data(QUAD[:3], tri)),
            ]
        )
        flat = flatten_model(read_nif(data))
        return [inst.shape.name for inst in flat.shapes]

    def test_the_near_level_only(self):
        self.assertEqual(self.shapes_drawn([(0.0, 2000.0), (2000.0, 12000.0)]), ["Near"])

    def test_overlapping_ranges_take_the_last(self):
        # both hold distance 0: OpenMW keeps the later child's
        self.assertEqual(self.shapes_drawn([(0.0, 12000.0), (0.0, 2000.0)]), ["Far"])

    def test_none_from_zero_take_the_nearest(self):
        self.assertEqual(self.shapes_drawn([(500.0, 2000.0), (100.0, 400.0)]), ["Far"])

    def test_a_child_without_a_range_is_never_drawn(self):
        self.assertEqual(self.shapes_drawn([(1000.0, 2000.0)]), ["Near"])
        self.assertEqual(self.shapes_drawn([]), [])


class MaterialTest(unittest.TestCase):
    def material(self, data):
        return flatten_model(read_nif(data)).shapes[0].material

    def test_texture_material_and_alpha(self):
        m = self.material(barrel())
        self.assertEqual(m.texture, "Tx_Barrel_01.tga")
        self.assertEqual(m.clamp, 3)
        self.assertEqual((m.alpha_flags, m.alpha_threshold), (0x12ED, 128))
        self.assertEqual(m.diffuse, (1, 1, 1, 1))

    def test_properties_inherited_and_overridden(self):
        data = nif(
            [
                ("NiNode", node("Root", children=[1], properties=[3, 4])),
                ("NiTriShape", shape("Tri A", 2, properties=[5])),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2)])),
                ("NiAlphaProperty", alpha_property(0x00ED, 10)),
                ("NiZBufferProperty", zbuffer_property(1)),
                ("NiAlphaProperty", alpha_property(0x1200, 77)),
            ]
        )
        m = self.material(data)
        self.assertEqual((m.alpha_flags, m.alpha_threshold), (0x1200, 77))
        self.assertEqual(m.render_flags, RENDER_NO_DEPTH_WRITE)

    def test_two_sided(self):
        data = one_shape(properties=[3], extra_records=[("NiStencilProperty", stencil_property(3))])
        self.assertEqual(self.material(data).render_flags, RENDER_TWO_SIDED)

    def test_vertex_colors(self):
        # Colors present and no property: they light ambient and diffuse.
        m = self.material(one_shape(colors=True))
        self.assertEqual(m.vertex_colors, VERTEX_COLOR_AMBIENT_DIFFUSE)
        # A property can switch them off.
        prop = [("NiVertexColorProperty", vertex_color_property(0, 1))]
        m = self.material(one_shape(properties=[3], extra_records=prop, colors=True))
        self.assertEqual(m.vertex_colors, VERTEX_COLOR_NONE)
        # Lighting "emissive only" drops diffuse and ambient but keeps alpha.
        records = [
            ("NiVertexColorProperty", vertex_color_property(2, 0)),
            ("NiMaterialProperty", material_property()),
        ]
        m = self.material(one_shape(properties=[3, 4], extra_records=records, colors=True))
        self.assertEqual(m.diffuse, (0, 0, 0, 1))
        self.assertEqual(m.ambient, (0, 0, 0))

    def test_missing_vertex_colors_fall_back_to_white(self):
        records = [("NiVertexColorProperty", vertex_color_property(1, 1))]
        m = self.material(one_shape(properties=[3], extra_records=records))
        self.assertEqual(m.vertex_colors, VERTEX_COLOR_NONE)
        self.assertEqual(m.emissive, (1, 1, 1))


class BuildTest(unittest.TestCase):
    def test_quantized_positions_are_close(self):
        model = build_model(flatten_model(read_nif(barrel())))
        self.assertEqual(model.center, (0.5, 0.5, 0))
        for p, original in zip(model.positions, [(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0)]):
            restored = [model.center[k] + p[k] * model.scale for k in range(3)]
            for k in range(3):
                self.assertAlmostEqual(restored[k], original[k], delta=model.scale)
        self.assertEqual(max(abs(c) for p in model.positions for c in p), 32767)
        self.assertAlmostEqual(model.radius, math.sqrt(0.5))

    def test_attributes_deduplicated_separately(self):
        model = build_model(flatten_model(read_nif(barrel())))
        self.assertEqual(len(model.positions), 4)
        self.assertEqual(model.normals, [(0, 0, 64)])  # all four normals are the same
        self.assertEqual(model.uvs, [(8192, 8192)])  # 0.5 with 14 fractional bits
        self.assertEqual(model.uv_frac, 14)
        batch = model.batches[0]
        self.assertEqual(batch.attributes, ATTR_NORMAL | ATTR_UV)
        self.assertEqual(batch.indices[:3], [(0, 0, 0), (1, 0, 0), (2, 0, 0)])

    def test_broken_normals_made_from_triangles(self):
        # MOP's w_nord_battleaxe and ex_dwrv_steamstack00 have NaN normals
        flat = flatten_model(read_nif(barrel()))
        data = flat.shapes[0].data
        nan = float("nan")
        data.normals = list(data.normals)
        a, b, c = flat.shapes[0].triangles[0]
        data.normals[3 * a : 3 * a + 3] = [nan, nan, nan]
        model = build_model(flat)
        self.assertIn("broken normals (NaN) made from their triangles", flat.notes)
        for n in model.normals:
            self.assertTrue(all(-64 <= x <= 64 for x in n))
            self.assertGreater(sum(x * x for x in n), 60 * 60)  # a unit normal
        # the vertex's normal faces the way its triangles do
        world = [
            flat.shapes[0].transform.apply(data.vertices[i : i + 3]) for i in (3 * a, 3 * b, 3 * c)
        ]
        e1 = [world[1][k] - world[0][k] for k in range(3)]
        e2 = [world[2][k] - world[0][k] for k in range(3)]
        face = (
            e1[1] * e2[2] - e1[2] * e2[1],
            e1[2] * e2[0] - e1[0] * e2[2],
            e1[0] * e2[1] - e1[1] * e2[0],
        )
        # the first triangle's first corner is vertex a
        first_batch = next(bt for bt in model.batches if bt.indices)
        made = model.normals[first_batch.indices[0][1]]
        self.assertGreater(sum(made[k] * face[k] for k in range(3)), 0)

    def test_broken_texture_coordinates_clamped(self):
        # Atlas's ex_colony_door04 and ex_colony_bardoor have u = -3e38
        flat = flatten_model(read_nif(barrel()))
        data = flat.shapes[0].data
        uvs = list(data.uv_sets[0])
        uvs[0] = -2.98e38
        uvs[2] = float("inf")
        data.uv_sets = [uvs] + list(data.uv_sets[1:])
        model = build_model(flat)
        self.assertIn("texture coordinates past 16 bits (broken data) clamped", flat.notes)
        usable = [abs(x) for x in uvs if abs(x) <= 32767]
        self.assertEqual(model.uv_frac, uv_frac_for(max(usable)))
        self.assertTrue(all(-32768 <= x <= 32767 for uv in model.uvs for x in uv))
        write_gmd(model)  # packs: no "argument out of range"

    def test_uv_frac(self):
        self.assertEqual(uv_frac_for(0.0), 14)
        self.assertEqual(uv_frac_for(1.0), 14)
        self.assertEqual(uv_frac_for(2.5), 13)
        self.assertEqual(uv_frac_for(40.0), 9)

    def test_batches_per_material_opaque_first(self):
        data = nif(
            [
                ("NiNode", node("Root", children=[1, 3, 4])),
                ("NiTriShape", shape("blended", 2, properties=[5])),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2)])),
                ("NiTriShape", shape("opaque 1", 2)),
                ("NiTriShape", shape("opaque 2", 2)),
                ("NiAlphaProperty", alpha_property(0x00ED)),
            ]
        )
        model = build_model(flatten_model(read_nif(data)))
        self.assertEqual(len(model.batches), 2)
        self.assertEqual(model.batches[0].material.alpha_flags, 0)
        self.assertEqual(model.batches[0].triangle_count, 2)  # both opaque shapes merged
        self.assertEqual(model.batches[1].material.alpha_flags, 0x00ED)

    def test_untextured_shapes_have_no_uvs(self):
        model = build_model(flatten_model(read_nif(one_shape(colors=True))))
        self.assertEqual(model.batches[0].attributes, ATTR_NORMAL | ATTR_COLOR)
        self.assertEqual(model.uvs, [])

    def test_array_size_limit(self):
        # GX skips vertices whose position index is 0xFFFF, so the limit is
        # 65,535 entries. Checked here with a lower limit.
        import mesh

        original = mesh.MAX_ENTRIES
        mesh.MAX_ENTRIES = 3
        try:
            with self.assertRaisesRegex(MeshError, "too many positions for 16-bit indices: 4"):
                build_model(flatten_model(read_nif(barrel())))
        finally:
            mesh.MAX_ENTRIES = original
        self.assertEqual(original, 0xFFFF)

    def test_nothing_to_draw(self):
        with self.assertRaisesRegex(MeshError, "nothing to draw"):
            build_model(flatten_model(read_nif(nif([("NiNode", node("Root"))]))))


def canonical(corners: list) -> list[tuple]:
    """Triangles from a flat corner list, each rotated to start at its
    smallest vertex (keeping its winding), sorted: equal for the same
    triangles in any order."""
    out = []
    for i in range(0, len(corners), 3):
        t = corners[i : i + 3]
        k = t.index(min(t))
        out.append(tuple(t[k:] + t[:k]))
    return sorted(out)


def strip_triangles(strip: list) -> list:
    """A strip unrolled the way GX draws it: odd triangles flipped."""
    out = []
    for k in range(len(strip) - 2):
        a, b, c = strip[k : k + 3]
        out.extend((a, b, c) if k % 2 == 0 else (b, a, c))
    return out


def quad_grid(n: int) -> list[tuple]:
    """n x n quads, two counterclockwise triangles each."""
    triangles = []
    for y in range(n):
        for x in range(n):
            a, b = y * (n + 1) + x, y * (n + 1) + x + 1
            c, d = a + n + 1, b + n + 1
            triangles += [(a, b, d), (a, d, c)]
    return triangles


class NodePositionTest(unittest.TestCase):
    def test_attach_light(self):
        holder = av_object("Holder", translation=(0, 0, 10)) + links(2) + links()
        attach = av_object("AttachLight", translation=(5, 0, 0)) + links() + links()
        root = av_object("Root", translation=(100, 100, 100)) + links(1) + links()
        data = read_nif(nif([("NiNode", root), ("NiNode", holder), ("NiNode", attach)]))
        # The root's own transform is ignored, as when flattening.
        self.assertEqual(node_position(data, "attachlight"), (5.0, 0.0, 10.0))
        self.assertIsNone(node_position(data, "nothing"))


class StripTest(unittest.TestCase):
    def test_grid_becomes_strips(self):
        triangles = quad_grid(8)
        strips, singles = triangle_strips(triangles)
        drawn = [v for strip in strips for v in strip_triangles(strip)]
        drawn += [v for t in singles for v in t]
        # Every triangle exactly once, facing the same way.
        self.assertEqual(canonical(drawn), canonical([v for t in triangles for v in t]))
        sent = sum(len(s) for s in strips) + 3 * len(singles)
        self.assertLess(sent, 1.5 * len(triangles))  # instead of 3 per triangle

    def test_unconnected_triangles_stay_single(self):
        strips, singles = triangle_strips([(0, 1, 2), (3, 4, 5)])
        self.assertEqual((strips, singles), ([], [(0, 1, 2), (3, 4, 5)]))

    def test_opposite_winding_not_joined(self):
        # Sharing an edge but facing opposite ways: a strip would flip one.
        strips, singles = triangle_strips([(0, 1, 2), (0, 1, 3)])
        self.assertEqual(strips, [])
        self.assertEqual(len(singles), 2)

    def test_quad(self):
        strips, singles = triangle_strips([(0, 1, 2), (0, 2, 3)])
        self.assertEqual(singles, [])
        self.assertEqual(len(strips), 1)
        self.assertEqual(canonical(strip_triangles(strips[0])), [(0, 1, 2), (0, 2, 3)])


class FileTest(unittest.TestCase):
    def test_display_list_layout(self):
        model = build_model(flatten_model(read_nif(barrel())))
        dl = display_list(model.batches[0])
        self.assertEqual(len(dl) % 32, 0)
        # The quad's two triangles share an edge: one strip of four vertices.
        self.assertEqual(dl[0], GX_TRIANGLESTRIP | GX_VTXFMT)
        self.assertEqual(struct.unpack(">H", dl[1:3])[0], 4)
        # Position, normal, and texture coordinate indices per vertex.
        first = struct.unpack(">3H", dl[3:9])
        self.assertEqual(first[1:], (0, 0))
        self.assertEqual(dl[3 + 4 * 6 :], bytes(len(dl) - 27))  # GX_NOP padding
        self.assertEqual(gmd_vertices_sent(write_gmd(model)), 4)

    def test_leftover_triangles_in_one_command(self):
        model = build_model(flatten_model(read_nif(barrel())))
        batch = model.batches[0]
        batch.indices = [(0, 0, 0), (1, 0, 0), (2, 0, 0), (0, 0, 0), (3, 0, 0), (2, 0, 0)]
        dl = display_list(batch)  # the second triangle faces the other way
        self.assertEqual(dl[0], GX_TRIANGLES | GX_VTXFMT)
        self.assertEqual(struct.unpack(">H", dl[1:3])[0], 6)

    def test_round_trip(self):
        model = build_model(flatten_model(read_nif(barrel())), lambda name: "textures/x.gtx")
        data = write_gmd(model)
        self.assertEqual(data[:4], b"GMDL")
        back = read_gmd(data)
        self.assertEqual(back.positions, model.positions)
        self.assertEqual(back.normals, model.normals)
        self.assertEqual(back.uvs, model.uvs)
        self.assertEqual(back.textures, ["textures/x.gtx"])
        self.assertAlmostEqual(back.scale, model.scale)
        self.assertEqual(canonical(back.batches[0].indices), canonical(model.batches[0].indices))
        self.assertEqual(back.batches[0].material.alpha_flags, 0x12ED)

    def test_blended_cutouts_get_an_alpha_test(self):
        model = build_model(flatten_model(read_nif(barrel())), lambda name: "textures/x.gtx")
        data = bytearray(write_gmd(model))
        fields = list(GMD_BATCH.unpack_from(data, GMD_HEADER_SIZE))
        fields[6] = 0x00ED  # blended only (SRC_ALPHA/INV_SRC_ALPHA), no test
        fields[8] |= RENDER_NO_DEPTH_WRITE
        GMD_BATCH.pack_into(data, GMD_HEADER_SIZE, *fields)
        same, changed = test_blended_cutouts(bytes(data), lambda name: False)
        self.assertEqual((same, changed), (bytes(data), 0))  # not a cut-out texture
        tested, changed = test_blended_cutouts(bytes(data), lambda name: name == "textures/x.gtx")
        self.assertEqual(changed, 1)
        material = read_gmd(tested).batches[0].material
        self.assertEqual(material.alpha_flags, 0x00ED | 0x0200 | (6 << 10))  # >= 128
        self.assertEqual(material.alpha_threshold, 128)
        self.assertFalse(material.render_flags & RENDER_NO_DEPTH_WRITE)
        # Already tested: left alone.
        self.assertEqual(test_blended_cutouts(tested, lambda name: True)[1], 0)

    def test_sections_are_32_byte_aligned(self):
        data = write_gmd(build_model(flatten_model(read_nif(one_shape(colors=True)))))
        offsets = struct.unpack_from(">8I", data, 32)
        for offset, count in zip(offsets[::2], offsets[1::2]):
            if count:
                self.assertEqual(offset % 32, 0)
        dl_offset = struct.unpack_from(">I", data, GMD_HEADER_SIZE)[0]
        self.assertEqual(dl_offset % 32, 0)
        self.assertEqual(len(data) % 32, 0)

    def test_not_a_gmd(self):
        with self.assertRaisesRegex(MeshError, "not a .gmd"):
            read_gmd(b"GTEX" + bytes(100))


class RenderTest(unittest.TestCase):
    def test_draws_something_in_the_middle(self):
        model = read_gmd(write_gmd(build_model(flatten_model(read_nif(barrel())))))
        width, height = 40, 30
        rgba = render(model, width, height)
        middle = 4 * (15 * width + 20)
        self.assertNotEqual(tuple(rgba[middle : middle + 3]), BACKGROUND)
        corner = rgba[0:3]
        self.assertEqual(tuple(corner), BACKGROUND)


class CommandTest(unittest.TestCase):
    def test_convert_writes_models_textures_and_listing(self):
        from test_texture import dds

        with tempfile.TemporaryDirectory() as tmp:
            data = Path(tmp) / "Data Files"
            (data / "meshes" / "o").mkdir(parents=True)
            (data / "Morrowind.esm").write_bytes(b"")  # marks the install
            (data / "textures").mkdir()
            (data / "meshes" / "o" / "barrel.nif").write_bytes(barrel())
            pixels = bytes([0, 0, 255, 255]) * 64
            (data / "textures" / "tx_barrel_01.dds").write_bytes(dds(8, 8, None, [pixels]))
            out = Path(tmp) / "out"
            for _ in range(2):  # converting again doesn't repeat the listing
                with contextlib.redirect_stdout(io.StringIO()) as report:
                    status = guarconv.main(
                        ["mesh", "convert", "--data", str(data), "o\\barrel.nif", "--out", str(out)]
                    )
                self.assertEqual(status, 0, report.getvalue())
            # A wrong name is reported, and the other models still convert.
            with contextlib.redirect_stdout(io.StringIO()) as report:
                status = guarconv.main(
                    ["mesh", "convert", "--data", str(data), "nope.nif", "o\\barrel.nif"]
                    + ["--out", str(out)]
                )
            self.assertEqual(status, 1)
            self.assertIn("error: nope.nif: not found", report.getvalue())
            self.assertIn("wrote 1 models", report.getvalue())
            # A near miss gets suggestions.
            with contextlib.redirect_stdout(io.StringIO()) as report:
                guarconv.main(
                    ["mesh", "convert", "--data", str(data), "o\\barel.nif", "--out", str(out)]
                )
            self.assertIn("similar: o\\barrel.nif", report.getvalue())
            self.assertTrue((out / "meshes" / "o" / "barrel.gmd").is_file())
            self.assertTrue((out / "textures" / "tx_barrel_01.gtx").is_file())
            self.assertEqual((out / "models.txt").read_text(), "meshes/o/barrel.gmd\n")
            model = read_gmd((out / "meshes" / "o" / "barrel.gmd").read_bytes())
            self.assertEqual(model.textures, ["textures/tx_barrel_01.gtx"])

            png = Path(tmp) / "barrel.png"
            with contextlib.redirect_stdout(io.StringIO()) as report:
                status = guarconv.main(
                    [
                        "mesh",
                        "preview",
                        str(out / "meshes" / "o" / "barrel.gmd"),
                        str(png),
                        "--width",
                        "32",
                        "--height",
                        "24",
                    ]
                )
            self.assertEqual(status, 0)
            self.assertNotIn("not found", report.getvalue())
            self.assertEqual(png.read_bytes()[:4], b"\x89PNG")

    def test_non_dds_texture_is_reported(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = Path(tmp) / "Data Files"
            (data / "meshes").mkdir(parents=True)
            (data / "Morrowind.esm").write_bytes(b"")  # marks the install
            (data / "textures").mkdir()
            (data / "meshes" / "barrel.nif").write_bytes(barrel())
            (data / "textures" / "tx_barrel_01.tga").write_bytes(b"not converted")
            out = Path(tmp) / "out"
            with contextlib.redirect_stdout(io.StringIO()) as report:
                status = guarconv.main(
                    ["mesh", "convert", "--data", str(data), "barrel.nif", "--out", str(out)]
                )
            self.assertEqual(status, 1)
            self.assertIn("not converted, only DDS textures convert so far", report.getvalue())
            self.assertTrue((out / "meshes" / "barrel.gmd").is_file())

    def test_info_shows_each_converted_shape(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "model.nif"
            records = [("NiVertexColorProperty", vertex_color_property(1, 1))]
            path.write_bytes(one_shape(properties=[3], extra_records=records, colors=True))
            with contextlib.redirect_stdout(io.StringIO()) as report:
                self.assertEqual(guarconv.main(["mesh", "info", str(path)]), 0)
            text = report.getvalue()
            self.assertIn("as converted, per shape:", text)
            self.assertIn("vertex colors used as emissive: R 1.00-1.00", text)
            path.write_bytes(barrel())
            with contextlib.redirect_stdout(io.StringIO()) as report:
                guarconv.main(["mesh", "info", str(path)])
            self.assertIn(
                "alpha flags 0x12ed: blend SRC_ALPHA/INV_SRC_ALPHA, test GREATER 128",
                report.getvalue(),
            )

    def test_check_reports_conversion(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = Path(tmp) / "Data Files"
            (data / "meshes").mkdir(parents=True)
            (data / "Morrowind.esm").write_bytes(b"")  # marks the install
            (data / "meshes" / "barrel.nif").write_bytes(barrel())
            (data / "meshes" / "empty.nif").write_bytes(nif([("NiNode", node("Root"))]))
            report = io.StringIO()
            with contextlib.redirect_stdout(report), contextlib.redirect_stderr(io.StringIO()):
                guarconv.main(["mesh", "check", "--data", str(data)])
            text = report.getvalue()
            self.assertIn("converted to .gmd: 1 models, 1 with nothing to draw yet, 0 errors", text)


if __name__ == "__main__":
    unittest.main()

"""Tests for the NIF reader, using small files built byte by byte here.

The writer below follows the same 4.0.0.2 layouts as nif.py, field by field,
so these tests mostly catch reading mistakes (wrong order, missed fields)
when the reader changes. The real check is 'guarconv mesh check' on the
game's own 5,800 models, which must all read to the last byte.
"""

import contextlib
import io
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import guarconv  # noqa: E402
from nif import (  # noqa: E402
    NIF_HEADER,
    NifError,
    describe_tree,
    read_nif,
    texture_names,
    triangle_count,
)

# ---- writing NIF files --------------------------------------------------------


def u8(v):
    return struct.pack("<B", v)


def u16(v):
    return struct.pack("<H", v)


def u32(v):
    return struct.pack("<I", v)


def i32(v):
    return struct.pack("<i", v)


def f32(*vs):
    return struct.pack(f"<{len(vs)}f", *vs)


def boolean(v):
    return i32(1 if v else 0)


def string(s):
    return u32(len(s)) + s.encode("latin-1")


def links(*ls):
    return u32(len(ls)) + b"".join(i32(x) for x in ls)


IDENTITY = (1, 0, 0, 0, 1, 0, 0, 0, 1)


def object_net(name="", extra=-1, controller=-1):
    return string(name) + i32(extra) + i32(controller)


def av_object(name="", properties=(), controller=-1, bounds=None, translation=(0, 0, 0)):
    out = object_net(name, controller=controller)
    out += u16(0x000C) + f32(*translation) + f32(*IDENTITY) + f32(1.0) + f32(0, 0, 0)
    out += links(*properties)
    if bounds is None:
        out += boolean(False)
    else:
        out += boolean(True) + bounds
    return out


def node(name="", children=(), properties=(), controller=-1, bounds=None):
    return av_object(name, properties, controller, bounds) + links(*children) + links()


def shape(name, data, properties=(), skin=-1):
    return av_object(name, properties) + i32(data) + i32(skin)


def geometry_data(vertices, normals=True, colors=False, uv_sets=1):
    n = len(vertices)
    out = u16(n)
    out += boolean(True) + b"".join(f32(*v) for v in vertices)
    out += boolean(normals) + (f32(*([0, 0, 1] * n)) if normals else b"")
    out += f32(0, 0, 0) + f32(10.0)
    out += boolean(colors) + (f32(*([1, 1, 1, 1] * n)) if colors else b"")
    out += u16(uv_sets) + boolean(uv_sets > 0)
    for _ in range(uv_sets):
        out += f32(*([0.5, 0.5] * n))
    return out


def tri_shape_data(vertices, triangles, **kw):
    out = geometry_data(vertices, **kw) + u16(len(triangles))
    out += u32(3 * len(triangles)) + b"".join(u16(i) for t in triangles for i in t)
    out += u16(1) + u16(2) + u16(0) + u16(3)  # one match group of two vertices
    return out


def tri_strips_data(vertices, strips):
    out = geometry_data(vertices) + u16(sum(len(s) - 2 for s in strips))
    out += u16(len(strips)) + b"".join(u16(len(s)) for s in strips)
    out += b"".join(u16(i) for s in strips for i in s)
    return out


def texturing_property(source, bump=False):
    def texture(link):
        return boolean(True) + i32(link) + u32(3) + u32(2) + u32(0) + b"\0" * 6

    out = object_net() + u16(0) + u32(2) + u32(7)
    out += texture(source)
    out += boolean(False) * 4
    if bump:
        out += texture(source) + f32(1, 0) + f32(1, 0, 0, 1)
    else:
        out += boolean(False)
    out += boolean(False)
    return out


def source_texture(filename):
    return object_net() + u8(1) + string(filename) + u32(5) + u32(2) + u32(3) + u8(1)


def material_property():
    return object_net("mat") + u16(1) + f32(*[1] * 12) + f32(0.0) + f32(1.0)


def alpha_property(flags=0x12ED, threshold=128):
    return object_net() + u16(flags) + u8(threshold)


def nif(records, roots=(0,), version=0x04000002):
    out = NIF_HEADER + u32(version) + u32(len(records))
    for type_name, body in records:
        out += string(type_name) + body
    return out + links(*roots)


QUAD = [(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0)]


def barrel():
    """A root node with one textured, two-triangle shape."""
    return nif(
        [
            ("NiNode", node("Barrel", children=[1])),
            ("NiTriShape", shape("Tri Barrel", 2, properties=[3, 5, 6])),
            ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2), (0, 2, 3)])),
            ("NiTexturingProperty", texturing_property(4)),
            ("NiSourceTexture", source_texture("Tx_Barrel_01.tga")),
            ("NiMaterialProperty", material_property()),
            ("NiAlphaProperty", alpha_property()),
        ]
    )


# ---- tests ---------------------------------------------------------------------


class ReadTest(unittest.TestCase):
    def test_reads_a_textured_shape(self):
        model = read_nif(barrel(), "barrel.nif")
        self.assertEqual(model.roots, [0])
        root = model.records[0]
        self.assertEqual((root.type, root.name, root.children), ("NiNode", "Barrel", (1,)))
        tri = model.get(root.children[0])
        self.assertEqual(tri.type, "NiTriShape")
        data = model.get(tri.data)
        self.assertEqual(data.num_vertices, 4)
        self.assertEqual(data.vertices[3:6], (1.0, 0.0, 0.0))
        self.assertEqual(len(data.normals), 12)
        self.assertEqual(data.colors, ())
        self.assertEqual(len(data.uv_sets), 1)
        self.assertEqual(data.triangles, (0, 1, 2, 0, 2, 3))
        self.assertEqual(data.match_groups, [(0, 3)])
        self.assertEqual(triangle_count(data), 2)
        texturing = model.get(tri.properties[0])
        self.assertEqual(texturing.apply_mode, 2)
        self.assertEqual(len(texturing.textures), 7)
        self.assertEqual(texturing.textures[0]["clamp"], 3)
        self.assertIsNone(texturing.textures[1])
        self.assertEqual(texture_names(model), ["Tx_Barrel_01.tga"])
        material = model.get(tri.properties[1])
        self.assertEqual(material.alpha, 1.0)
        alpha = model.get(tri.properties[2])
        self.assertEqual((alpha.flags, alpha.threshold), (0x12ED, 128))

    def test_bump_map_slot_has_extra_fields(self):
        data = nif(
            [
                ("NiTexturingProperty", texturing_property(1, bump=True)),
                ("NiSourceTexture", source_texture("a.tga")),
            ]
        )
        prop = read_nif(data).records[0]
        self.assertEqual(prop.bump_map_matrix, (1.0, 0.0, 0.0, 1.0))

    def test_triangle_strips(self):
        data = nif(
            [
                ("NiTriStrips", shape("strip", 1)),
                ("NiTriStripsData", tri_strips_data(QUAD, [[0, 1, 3, 2], [0, 1, 2]])),
            ]
        )
        strips = read_nif(data).records[1]
        self.assertEqual(strips.strips, [(0, 1, 3, 2), (0, 1, 2)])
        self.assertEqual(triangle_count(strips), 3)

    def test_vertex_colors_and_no_uvs(self):
        data = nif(
            [
                ("NiTriShape", shape("s", 1)),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2)], colors=True, uv_sets=0)),
            ]
        )
        geom = read_nif(data).records[1]
        self.assertEqual(len(geom.colors), 16)
        self.assertEqual(geom.uv_sets, [])

    def test_uv_count_ignored_when_flag_is_off(self):
        # The UV set count is only used when the "has UVs" flag is set.
        body = geometry_data(QUAD, uv_sets=0)
        body = body[:-6] + u16(2) + boolean(False)
        body += u16(0) + u32(0) + u16(0)  # no triangles or match groups
        geom = read_nif(nif([("NiTriShapeData", body)])).records[0]
        self.assertEqual(geom.uv_sets, [])

    def test_bounding_volumes(self):
        box = u32(1) + f32(0, 0, 0) + f32(*IDENTITY) + f32(1, 2, 3)
        union = u32(4) + u32(2) + u32(0) + f32(1, 2, 3, 4) + u32(0xFFFFFFFF)
        data = nif(
            [("RootCollisionNode", node(bounds=box)), ("NiNode", node(bounds=union))],
            roots=(0, 1),
        )
        a, b = read_nif(data).records
        self.assertEqual(a.bounds["type"], "box")
        self.assertEqual(a.bounds["extents"], (1.0, 2.0, 3.0))
        self.assertEqual([c["type"] for c in b.bounds["children"]], ["sphere", "base"])

    def test_skinning(self):
        bone = f32(*IDENTITY) + f32(0, 0, 0) + f32(1.0) + f32(0, 0, 0, 5)
        bone += u16(2) + u16(0) + f32(0.25) + u16(3) + f32(1.0)
        skin_data = f32(*IDENTITY) + f32(1, 2, 3) + f32(1.0) + u32(1) + i32(-1) + bone
        data = nif(
            [
                ("NiNode", node("Bip01", children=[1, 4])),
                ("NiTriShape", shape("body", 2, skin=3)),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2)])),
                ("NiSkinInstance", i32(5) + i32(0) + links(4)),
                ("NiNode", node("Bip01 Spine")),
                ("NiSkinData", skin_data),
            ]
        )
        model = read_nif(data)
        skin = model.records[5]
        self.assertEqual(skin.translation, (1.0, 2.0, 3.0))
        self.assertEqual(skin.bones[0]["weights"], [(0, 0.25), (3, 1.0)])
        self.assertIn("skinned", describe_tree(model)[1])


class AnimationTest(unittest.TestCase):
    def time_controller(self, target, data):
        return i32(-1) + u16(8) + f32(1, 0, 0, 2) + i32(target) + i32(data)

    def test_keyframe_data_with_every_key_type(self):
        keys = u32(2) + u32(4)  # XYZ rotations: three float key maps follow
        keys += u32(0)  # axis order
        keys += u32(1) + u32(1) + f32(0, 0.5)  # linear
        keys += u32(1) + u32(2) + f32(0, 0.5, 0.1, 0.2)  # quadratic: value, in, out
        keys += u32(1) + u32(3) + f32(0, 0.5, 0, 0, 0)  # TCB
        keys += u32(1) + u32(5) + f32(0, 1, 2, 3)  # constant translation
        keys += u32(0)  # no scales: no interpolation type follows
        data = nif(
            [
                ("NiNode", node("n", controller=1)),
                ("NiKeyframeController", self.time_controller(0, 2)),
                ("NiKeyframeData", keys),
            ]
        )
        kf = read_nif(data).records[2]
        self.assertEqual(kf.axis_order, 0)
        self.assertEqual([m["interpolation"] for m in kf.xyz_rotations], [1, 2, 3])
        self.assertEqual(len(kf.xyz_rotations[1]["keys"][0]), 4)  # time, value, in, out
        self.assertEqual(len(kf.xyz_rotations[2]["keys"][0]), 5)  # time, value, T, C, B
        self.assertEqual(kf.translations["keys"], [(0.0, 1.0, 2.0, 3.0)])
        self.assertEqual(kf.scales["keys"], [])

    def test_quadratic_quaternions_have_no_tangents(self):
        keys = u32(2) + u32(2) + f32(0, 1, 0, 0, 0) + f32(1, 0, 1, 0, 0)
        keys += u32(0) + u32(0)
        kf = read_nif(nif([("NiKeyframeData", keys)])).records[0]
        self.assertEqual(len(kf.rotations["keys"]), 2)
        self.assertEqual(len(kf.rotations["keys"][0]), 5)

    def test_morph_keys_always_have_a_type(self):
        morph = u32(1) + u32(2) + u8(1)
        morph += u32(0) + u32(1) + f32(*[0] * 6)  # no keys, but an interpolation type
        data = nif(
            [
                ("NiGeomMorpherController", self.time_controller(-1, 1) + u8(1)),
                ("NiMorphData", morph),
            ]
        )
        model = read_nif(data)
        self.assertTrue(model.records[0].always_active)
        self.assertEqual(len(model.records[1].morphs[0]["vertices"]), 6)

    def test_text_keys_and_visibility(self):
        text = i32(-1) + u32(0) + u32(2) + f32(0) + string("Idle: Start") + f32(2)
        text += string("Idle: Stop")
        vis = u32(2) + f32(0) + u8(1) + f32(1) + u8(0)
        data = nif(
            [
                ("NiSequenceStreamHelper", object_net("seq", extra=1)),
                ("NiTextKeyExtraData", text),
                ("NiVisData", vis),
            ],
            roots=(0,),
        )
        model = read_nif(data)
        self.assertEqual(model.records[1].keys[1], (2.0, "Idle: Stop"))
        self.assertEqual(model.records[2].keys, [(0.0, 1), (1.0, 0)])

    def test_unknown_interpolation_is_an_error(self):
        with self.assertRaisesRegex(NifError, "interpolation type 9"):
            read_nif(nif([("NiFloatData", u32(1) + u32(9) + f32(0, 0))]))


class ParticleTest(unittest.TestCase):
    def test_particle_system(self):
        controller = i32(-1) + u16(0) + f32(1, 0, 0, 1) + i32(0)
        controller += f32(*[0] * 6) + f32(0, 0, 1) + f32(1, 1, 1, 1) + f32(1)
        controller += f32(0, 1) + u8(0) + f32(10, 2, 0.5) + u16(0) + f32(1, 1, 1) + i32(0)
        controller += u16(0) + f32(0) + u16(0) + f32(0, 0)
        controller += u16(2) + u16(1)
        controller += (f32(*[0] * 9) + u16(0) + u16(0)) * 2
        controller += i32(-1) + i32(2) + i32(-1) + u8(0)
        particles = geometry_data(QUAD[:2], normals=False, uv_sets=0)
        particles += u16(2) + f32(0.5) + u16(1) + boolean(True) + f32(1, 2)
        particles += boolean(True) + f32(*[0, 0, 0, 1] * 2)
        data = nif(
            [
                ("NiRotatingParticles", av_object("p", controller=1) + i32(3) + i32(-1)),
                ("NiParticleSystemController", controller),
                ("NiParticleGrowFade", i32(4) + i32(1) + f32(0.1, 0.2)),
                ("NiRotatingParticlesData", particles),
                ("NiGravity", i32(-1) + i32(1) + f32(0, 1) + u32(0) + f32(0, 0, 0, 0, 0, -1)),
            ]
        )
        model = read_nif(data)
        self.assertEqual(len(model.records[1].particles), 2)
        self.assertEqual(model.records[1].birth_rate, 10.0)
        self.assertEqual(model.records[3].sizes, (1.0, 2.0))


class ErrorTest(unittest.TestCase):
    def test_trailing_bytes(self):
        with self.assertRaisesRegex(NifError, "4 bytes left over"):
            read_nif(barrel() + b"\0" * 4, "x.nif")

    def test_truncated_file_names_the_record(self):
        data = barrel()
        cut = data.index(b"NiTriShapeData") + 30
        with self.assertRaisesRegex(NifError, r"x\.nif: in NiTriShapeData \(record 2\)"):
            read_nif(data[:cut], "x.nif")

    def test_unknown_record_type(self):
        with self.assertRaisesRegex(NifError, "unknown type 'NiMystery'"):
            read_nif(nif([("NiMystery", b"")]))

    def test_wrong_version(self):
        with self.assertRaisesRegex(NifError, "version 0x04000001"):
            read_nif(nif([], roots=(), version=0x04000001))

    def test_not_a_nif(self):
        with self.assertRaisesRegex(NifError, "not a Morrowind NIF"):
            read_nif(b"Gamebryo File Format, Version 20.0.0.5\n")

    def test_bad_link(self):
        with self.assertRaisesRegex(NifError, "children link 7 is invalid"):
            read_nif(nif([("NiNode", node(children=[7]))]))

    def test_bad_root(self):
        with self.assertRaisesRegex(NifError, "root link 3"):
            read_nif(nif([("NiNode", node())], roots=(3,)))


class CommandTest(unittest.TestCase):
    def test_check_reports_every_model(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = Path(tmp) / "Data Files"
            (data / "meshes" / "x").mkdir(parents=True)
            (data / "Morrowind.esm").write_bytes(b"")  # marks the install
            (data / "textures").mkdir()
            (data / "meshes" / "x" / "barrel.nif").write_bytes(barrel())
            (data / "meshes" / "broken.nif").write_bytes(barrel()[:-6])
            # The model names a .tga; the game finds the .dds instead.
            (data / "textures" / "tx_barrel_01.dds").write_bytes(b"")
            report = io.StringIO()
            with contextlib.redirect_stdout(report), contextlib.redirect_stderr(io.StringIO()):
                status = guarconv.main(["mesh", "check", "--data", str(data)])
            text = report.getvalue()
            self.assertEqual(status, 1)
            self.assertIn("2 files", text)
            self.assertIn("1 read, 1 failed", text)
            self.assertIn("1 shapes: 4 vertices, 2 triangles", text)
            self.assertIn("textures named: 1 different, 0 not found", text)
            self.assertIn("NiTriShapeData", text)
            self.assertIn("meshes\\broken.nif", text)

    def test_info(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "barrel.nif"
            path.write_bytes(barrel())
            report = io.StringIO()
            with contextlib.redirect_stdout(report):
                status = guarconv.main(["mesh", "info", str(path)])
            self.assertEqual(status, 0)
            text = report.getvalue()
            self.assertIn("7 records, 1 root", text)
            self.assertIn(
                "NiTriShape 'Tri Barrel': 4 vertices, 2 triangles, 1 UV set, "
                "texture Tx_Barrel_01.tga",
                text,
            )

    def test_texture_candidates(self):
        # OpenMW's order: .dds first, then the name as written, then both
        # directly in textures\\.
        self.assertEqual(
            guarconv.texture_candidates("Tx_A.tga"), ["textures\\tx_a.dds", "textures\\tx_a.tga"]
        )
        self.assertEqual(
            guarconv.texture_candidates("textures/b/c.bmp"),
            ["textures\\b\\c.dds", "textures\\b\\c.bmp", "textures\\c.dds", "textures\\c.bmp"],
        )
        # Anything before a textures folder is dropped.
        self.assertEqual(
            guarconv.texture_candidates("Data Files\\Textures\\x.dds")[0], "textures\\x.dds"
        )
        # "textures" only counts as a whole folder name.
        self.assertEqual(
            guarconv.texture_candidates("mytextures\\y.tga")[0], "textures\\mytextures\\y.dds"
        )
        self.assertEqual(guarconv.texture_candidates("bookart\\z.tga")[0], "bookart\\z.dds")


if __name__ == "__main__":
    unittest.main()

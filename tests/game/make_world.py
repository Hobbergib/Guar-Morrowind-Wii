"""Makes a small made-up game for the automated runs (tools/autotest.py):
no Morrowind files needed. Writes a "Data Files" folder (Morrowind.esm,
meshes, textures) that guarconv pack build turns into a pack.

Outside, Seyda Neen's cell (-2, -9), flat land, with two doors near where
coe puts you (the middle of the cell, -12288 -69632): north, one into "Test
Room"; and, once back out, east of where its way out leads, one into "Dense
Room". In Test Room, you stand at 0 0 0 facing north with doors all round,
about 150 away: north, the way out (to -12288 -69932, facing south); east, a
locked one; west, one to "Test" (the pack only has "Test Room"); south, one
to an exterior the pack doesn't have; north-east, a slab that swings open;
north-west, one whose model has no collision. Dense Room's floor is 8,192
collision triangles, with a basement floor 600 below it (placed first, so
it's gathered first); its door puts you at 100 100 0, on the floor.

Usage: python3 tests/game/make_world.py OUT_DIR
"""

import math
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "converter"))
sys.path.insert(0, str(ROOT / "tools" / "converter" / "tests"))

from esm import Header, write_content_file, zstring  # noqa: E402
from test_cells import interior_with_light, placed  # noqa: E402
from test_collision import string_extra  # noqa: E402
from test_loadorder import exterior, named, sub  # noqa: E402
from test_nif import (  # noqa: E402
    boolean,
    f32,
    links,
    material_property,
    nif,
    node,
    object_net,
    shape,
    source_texture,
    texturing_property,
    tri_shape_data,
    u16,
)
from test_terrain import land, ltex  # noqa: E402
from test_texture import dds  # noqa: E402

X0, Y0 = -12288.0, -69632.0  # the middle of exterior -2, -9
IDENTITY = (1, 0, 0, 0, 1, 0, 0, 0, 1)


def textured(name, vertices, triangles, extra_text=None):
    """A model of one textured shape; extra_text: a string on its root
    ("NC": no collision)."""
    records = []
    if extra_text is None:
        records.append(("NiNode", node(name, children=[1])))
    else:
        root = object_net(name, extra=5) + u16(0x0C) + f32(0, 0, 0) + f32(*IDENTITY)
        root += f32(1) + f32(0, 0, 0) + links() + boolean(False) + links(1) + links()
        records.append(("NiNode", root))
    records += [
        ("NiTriShape", shape("Tri " + name, 2, properties=[3, 4])),
        ("NiTriShapeData", tri_shape_data(vertices, triangles)),
        ("NiTexturingProperty", texturing_property(6 if extra_text else 5)),
        ("NiMaterialProperty", material_property()),
    ]
    if extra_text is not None:
        records.append(("NiStringExtraData", string_extra(extra_text)))
    records.append(("NiSourceTexture", source_texture("tx_test.tga")))
    return nif(records)


def box(name, lo, hi, extra_text=None):
    """A box from corner lo to corner hi, in the model's own space."""
    v = [(x, y, z) for z in (lo[2], hi[2]) for y in (lo[1], hi[1]) for x in (lo[0], hi[0])]
    faces = [(0, 2, 3, 1), (4, 5, 7, 6), (0, 1, 5, 4), (2, 6, 7, 3), (0, 4, 6, 2), (1, 3, 7, 5)]
    tris = [t for a, b, c, d in faces for t in ((a, b, c), (a, c, d))]
    return textured(name, v, tris, extra_text)


def grid_floor(name, quads, size):
    """A flat floor at z 0: quads x quads squares of size units, two
    triangles each, centered on the origin."""
    half = quads * size / 2
    v = [
        (x * size - half, y * size - half, 0.0) for y in range(quads + 1) for x in range(quads + 1)
    ]
    tris = []
    for y in range(quads):
        for x in range(quads):
            a = y * (quads + 1) + x
            tris += [(a, a + 1, a + quads + 2), (a, a + quads + 2, a + quads + 1)]
    return textured(name, v, tris)


def door_record(obj, model, name):
    return named("DOOR", obj, sub("MODL", zstring(model)), sub("FNAM", zstring(name)))


def main(out: Path) -> None:
    meshes = out / "meshes" / "t"
    meshes.mkdir(parents=True, exist_ok=True)
    (out / "textures").mkdir(exist_ok=True)
    (out / "textures" / "tx_test.dds").write_bytes(
        dds(8, 8, None, [bytes([90, 140, 200, 255]) * 64])
    )
    models = {
        "floor": box("Floor", (-1024, -1024, -64), (1024, 1024, 0)),
        "door": box("Door", (-48, -8, 0), (48, 8, 160)),
        "slab": box("Slab", (0, -4, 0), (70, 4, 140)),  # its hinge is the origin
        "nc_door": box("NoCollision", (-48, -8, 0), (48, 8, 160), extra_text="NC"),
        "dense": grid_floor("Dense", 64, 32.0),
    }
    for stem, data in models.items():
        (meshes / f"{stem}.nif").write_bytes(data)

    def door_to(obj, number, pos, dest_cell, dest_pos, dest_yaw, lock=0, rot_z=0.0):
        group = placed(
            number, obj, pos, rot=(0.0, 0.0, rot_z), door_to=(dest_cell, dest_pos, dest_yaw)
        )
        if lock:
            group.append(sub("FLTV", struct.pack("<i", lock)))
        return group

    out_dest = (X0, Y0 - 300.0, 0.0)
    records = [
        named("STAT", "test_floor", sub("MODL", zstring("t\\floor.nif"))),
        named("STAT", "dense_floor", sub("MODL", zstring("t\\dense.nif"))),
        door_record("door_in", "t\\door.nif", "Front Door"),
        door_record("door_out", "t\\door.nif", "Way Out"),
        door_record("door_locked", "t\\door.nif", "Locked Door"),
        door_record("door_nowhere", "t\\door.nif", "Door to Nowhere"),
        door_record("door_swing", "t\\slab.nif", "Swinging Door"),
        door_record("door_nc", "t\\nc_door.nif", "No Collision Door"),
        door_record("door_dense", "t\\door.nif", "Dense Door"),
        interior_with_light(
            "Test Room",
            0x00404040,
            0x00FFFFFF,
            placed(100, "test_floor"),
            door_to("door_out", 101, (0.0, 150.0, 0.0), None, out_dest, math.pi),
            door_to("door_locked", 102, (150.0, 0.0, 0.0), None, out_dest, 0.0, lock=50),
            door_to("door_nowhere", 103, (-150.0, 0.0, 0.0), "Test", (0.0, 0.0, 0.0), 0.0),
            door_to(
                "door_nowhere",
                104,
                (0.0, -150.0, 0.0),
                None,
                (30 * 8192.0 + 100, 30 * 8192.0 + 100, 0.0),
                0.0,
            ),
            placed(105, "door_swing", (70.0, 100.0, 0.0)),
            door_to("door_nc", 106, (-110.0, 110.0, 0.0), None, out_dest, 0.0),
        ),
        named("STAT", "basement", sub("MODL", zstring("t\\floor.nif"))),
        interior_with_light(
            "Dense Room",
            0x00404040,
            0x00FFFFFF,
            placed(199, "basement", (0.0, 0.0, -600.0)),
            placed(200, "dense_floor"),
            door_to("door_out", 201, (0.0, 300.0, 0.0), None, out_dest, 0.0),
        ),
        exterior(
            -2,
            -9,
            door_to("door_in", 300, (X0, Y0 + 150.0, 0.0), "Test Room", (0.0, 0.0, 0.0), 0.0),
            door_to(
                "door_dense",
                301,
                (X0 + 150.0, Y0 - 300.0, 0.0),
                "Dense Room",
                (100.0, 100.0, 50.0),
                0.0,
            ),
        ),
    ]
    records.append(ltex("test", 0, "tx_test.dds"))
    for cy in range(-10, -7):
        for cx in range(-3, 0):
            records.append(land(cx, cy, vtex=[1] * 256))
            if (cx, cy) != (-2, -9):
                records.append(exterior(cx, cy))
    write_content_file(out / "Morrowind.esm", Header(), records)
    print(f"wrote a test game to {out}")


if __name__ == "__main__":
    main(Path(sys.argv[1]))

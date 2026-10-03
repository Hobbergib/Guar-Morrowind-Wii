"""Cells for the pack: the objects placed in each cell, ready to draw
(.gcl files, docs/formats.md).

For every cell in the merged world, the converter keeps the placed objects
whose models are in the pack and precomputes, per object:

* its world matrix (position, rotation, and scale), the way OpenMW places
  objects (apps/openmw/mwworld/scene.cpp): objects turn about Z, then Y,
  then X, each angle negated; actors (creatures, NPCs) only turn about Z;
* its bounding sphere in world space, for culling.

Objects are grouped by model, so the engine draws each model's copies in a
row. Interiors also get their lighting (AMBI) and the place the player
arrives at through a door, which is where a console "coc" puts the camera.

Not converted yet: terrain, actors with skinned models, lights as light
sources, and moved references (MVRF), which stay in their original cell.
"""

from __future__ import annotations

import math
import struct
from dataclasses import dataclass, field

from budget import model_pack_name
from esm import ENCODING, cell_key
from mesh import GMD_HEADER
from pack import normalize

GCL_MAGIC = b"GCEL"
GCL_VERSION = 1
GCL_HEADER = struct.Struct(">4sHHIIII4B4B4Bf3f3f3ff16x")  # 96 bytes
GCL_MODEL = struct.Struct(">IIII")  # name offset, first ref, ref count, reserved
GCL_REF = struct.Struct(">12f3ff")  # 3x4 matrix, sphere center and radius: 64 bytes

CELL_FLAG_INTERIOR = 0x01
CELL_FLAG_WATER = 0x02
CELL_FLAG_QUASI_EXTERIOR = 0x80
GCL_FLAG_INTERIOR = 0x0001
GCL_FLAG_HAS_ENTRANCE = 0x0002  # the start position is a door's destination
GCL_FLAG_HAS_LIGHTING = 0x0004  # the cell has its own ambient and sunlight (AMBI)

ACTOR_TYPES = {"CREA", "NPC_"}

# OpenMW brightens dark interiors' ambient light to this relative
# luminance ([Shaders] minimum interior brightness, on by default).
MIN_INTERIOR_BRIGHTNESS = 0.08

CELLS_LIST_NAME = "pack/cells.txt"


@dataclass
class Placed:
    matrix: list[list[float]]  # 3 rows of 4: rotation x scale, then translation
    center: tuple[float, float, float]
    radius: float


@dataclass
class CellFile:
    pack_name: str
    label: str  # the cell's name, or "x,y" for exteriors
    interior: bool
    models: dict[str, list[Placed]] = field(default_factory=dict)
    skipped: int = 0  # placed objects whose models aren't in the pack
    data: bytes = b""


def cell_pack_name(key: tuple, name: str) -> str:
    """Where a cell goes in the pack: cells/int/<name>.gcl, cells/ext/<x>,<y>.gcl.
    Pack names are bytes as Latin-1, so a name keeps its original bytes."""
    if key[1] == "int":
        return normalize(f"cells/int/{name.encode(ENCODING, 'replace').decode('latin-1')}.gcl")
    return f"cells/ext/{key[2]},{key[3]}.gcl"


def rotation_matrix(rot: tuple[float, float, float], actor: bool) -> list[list[float]]:
    """OpenMW's makeOsgQuat (components/misc/convert.hpp): rotations about
    -Z, then -Y, then -X, as a matrix for column vectors. Actors only turn
    about Z (makeActorOsgQuat)."""
    rx, ry, rz = (0.0, 0.0, rot[2]) if actor else rot

    def about_x(a):
        c, s = math.cos(a), math.sin(a)
        return [[1, 0, 0], [0, c, -s], [0, s, c]]

    def about_y(a):
        c, s = math.cos(a), math.sin(a)
        return [[c, 0, s], [0, 1, 0], [-s, 0, c]]

    def about_z(a):
        c, s = math.cos(a), math.sin(a)
        return [[c, -s, 0], [s, c, 0], [0, 0, 1]]

    def mul(a, b):
        return [[sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)] for i in range(3)]

    # Z is applied first, so it's rightmost.
    return mul(about_x(-rx), mul(about_y(-ry), about_z(-rz)))


def place(pos, rot, scale: float, actor: bool, center, radius: float) -> Placed:
    r = rotation_matrix(rot, actor)
    matrix = [[r[i][0] * scale, r[i][1] * scale, r[i][2] * scale, pos[i]] for i in range(3)]
    world_center = tuple(
        sum(matrix[i][k] * center[k] for k in range(3)) + matrix[i][3] for i in range(3)
    )
    return Placed(matrix, world_center, radius * scale)


def _color(value: int) -> tuple[int, int, int, int]:
    """An ESM color (0x00BBGGRR) as RGBA bytes."""
    return (value & 0xFF, (value >> 8) & 0xFF, (value >> 16) & 0xFF, 255)


def _brighten(ambient: tuple[int, int, int, int]) -> tuple[int, int, int, int]:
    """OpenMW's minimum interior brightness (RenderingManager::configureAmbient)."""
    r, g, b = (c / 255 for c in ambient[:3])
    luminance = 0.2126 * r + 0.7152 * g + 0.0722 * b
    if luminance >= MIN_INTERIOR_BRIGHTNESS:
        return ambient
    if r == g == b == 0:
        r = g = b = MIN_INTERIOR_BRIGHTNESS
    else:
        f = MIN_INTERIOR_BRIGHTNESS / luminance
        r, g, b = r * f, g * f, b * f
    return (*(min(255, round(c * 255)) for c in (r, g, b)), 255)


def entrances(world) -> dict[str, tuple]:
    """Interior name (lowercase) -> (position, z rotation) where a door
    into it puts the player: the first door found, in load order."""
    found: dict[str, tuple] = {}
    for cell in world.cells.values():
        for ref in cell.refs.values():
            dest = next((s for s in ref.subrecords if s.tag == "DODT"), None)
            name = next((s.zstring() for s in ref.subrecords if s.tag == "DNAM"), None)
            if dest is None or not name or len(dest.data) < 24:
                continue
            pos_rot = struct.unpack_from("<6f", dest.data)
            found.setdefault(name.lower(), (pos_rot[:3], pos_rot[5]))
    return found


def object_models(world) -> dict[str, tuple[str, bool]]:
    """Object ID (lowercase) -> (its model's pack name, whether it's an actor)."""
    out = {}
    for key, (rec, _source) in world.records.items():
        if len(key) != 2 or not isinstance(key[1], str):
            continue
        model = rec.string("MODL")
        if model:
            out[key[1]] = (model_pack_name(model), key[0] in ACTOR_TYPES)
    return out


def model_bounds(gmd: bytes) -> tuple[tuple[float, float, float], float]:
    """A .gmd file's bounding sphere, in its own space."""
    fields = GMD_HEADER.unpack_from(gmd)
    return tuple(fields[6:9]), fields[9]


def build_cells(world, bounds: dict[str, tuple]) -> list[CellFile]:
    """bounds: model pack name -> its bounding sphere, for every model in
    the pack."""
    objects = object_models(world)
    doors = entrances(world)
    out = []
    for cell in world.cells.values():
        key = cell_key(cell.header)
        if key is None:
            continue
        name = cell.header.string("NAME") or ""
        interior = key[1] == "int"
        cf = CellFile(
            cell_pack_name(key, name), name if interior else f"{key[2]},{key[3]}", interior
        )
        for ref in cell.refs.values():
            subs = ref.subrecords
            if any(s.tag == "DELE" for s in subs):
                continue
            obj = next((s.zstring() for s in subs if s.tag == "NAME"), "").lower()
            if obj not in objects:
                continue  # no model: leveled lists, markers, sounds
            model, actor = objects[obj]
            if model not in bounds:
                cf.skipped += 1
                continue
            data = next((s.data for s in subs if s.tag == "DATA" and len(s.data) >= 24), None)
            if data is None:
                continue
            pos_rot = struct.unpack_from("<6f", data)
            scale_sub = next((s.data for s in subs if s.tag == "XSCL" and len(s.data) >= 4), None)
            scale = struct.unpack_from("<f", scale_sub)[0] if scale_sub else 1.0
            center, radius = bounds[model]
            placed = place(pos_rot[:3], pos_rot[3:], scale, actor, center, radius)
            cf.models.setdefault(model, []).append(placed)
        cf.data = write_gcl(cell.header, cf, doors.get(name.lower()) if interior else None)
        out.append(cf)
    return out


def write_gcl(header, cf: CellFile, entrance) -> bytes:
    flags = GCL_FLAG_INTERIOR if cf.interior else 0
    ambient = sunlight = fog = (0, 0, 0, 255)
    fog_density = 0.0
    ambi = header.first("AMBI")
    if ambi is not None and len(ambi.data) >= 16:
        a, s, f, fog_density = struct.unpack_from("<IIIf", ambi.data)
        ambient, sunlight, fog = _color(a), _color(s), _color(f)
        cell_flags = struct.unpack_from("<I", header.first("DATA").data)[0]
        if cf.interior and not cell_flags & CELL_FLAG_QUASI_EXTERIOR:
            ambient = _brighten(ambient)
        flags |= GCL_FLAG_HAS_LIGHTING

    refs = [p for placed in cf.models.values() for p in placed]
    if refs:
        lo = [min(p.center[k] - p.radius for p in refs) for k in range(3)]
        hi = [max(p.center[k] + p.radius for p in refs) for k in range(3)]
    else:
        lo = hi = [0.0, 0.0, 0.0]
    if entrance is not None:
        start, yaw = entrance
        flags |= GCL_FLAG_HAS_ENTRANCE
    else:
        start, yaw = [(lo[k] + hi[k]) / 2 for k in range(3)], 0.0

    names = bytearray()
    table = bytearray()
    names_start = GCL_HEADER.size + GCL_MODEL.size * len(cf.models)
    first = 0
    for model, placed in cf.models.items():
        table += GCL_MODEL.pack(names_start + len(names), first, len(placed), 0)
        names += model.encode("latin-1") + b"\0"
        first += len(placed)
    body = bytearray(table + names)
    refs_offset = GCL_HEADER.size + len(body)
    refs_offset += -refs_offset % 32
    body += bytes(refs_offset - GCL_HEADER.size - len(body))
    for p in refs:
        body += GCL_REF.pack(*(v for row in p.matrix for v in row), *p.center, p.radius)

    head = GCL_HEADER.pack(
        GCL_MAGIC,
        GCL_VERSION,
        flags,
        len(cf.models),
        len(refs),
        GCL_HEADER.size,
        refs_offset,
        *ambient,
        *sunlight,
        *fog,
        fog_density,
        *lo,
        *hi,
        *start,
        yaw,
    )
    return head + bytes(body)


def read_gcl(data: bytes) -> dict:
    """Reads a .gcl file back (for tests and reports)."""
    f = GCL_HEADER.unpack_from(data)
    if f[0] != GCL_MAGIC:
        raise ValueError("not a .gcl file")
    model_count, ref_count, models_offset, refs_offset = f[3:7]
    models = []
    for i in range(model_count):
        name_at, first, count, _ = GCL_MODEL.unpack_from(data, models_offset + GCL_MODEL.size * i)
        name = data[name_at : data.index(b"\0", name_at)].decode("latin-1")
        models.append((name, first, count))
    refs = [GCL_REF.unpack_from(data, refs_offset + GCL_REF.size * i) for i in range(ref_count)]
    return {
        "version": f[1],
        "flags": f[2],
        "models": models,
        "refs": refs,
        "ambient": f[7:11],
        "sunlight": f[11:15],
        "fog": f[15:19],
        "fog_density": f[19],
        "bounds": (f[20:23], f[23:26]),
        "start": f[26:29],
        "yaw": f[29],
    }


def cells_list(cells: list[CellFile]) -> bytes:
    """pack/cells.txt: one cell per line, "int" or "ext", a tab, the pack
    name, a tab, and the name the console's coc takes (interiors) or x,y."""
    lines = sorted(
        (b"int" if c.interior else b"ext")
        + b"\t"
        + c.pack_name.encode("latin-1")
        + b"\t"
        + c.label.encode(ENCODING, "replace")
        + b"\n"
        for c in cells
        if c.models
    )
    return b"".join(lines)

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

Lights (LIGH objects) become point lights, as OpenMW sets them up
(components/sceneutil/lightutil.cpp): placed at the model's "AttachLight"
node, with the attenuation Morrowind.ini's [LightAttenuation] gives. GX has
eight hardware lights; the cell's sun takes the last, so each object gets
up to seven point lights, chosen here: the ones that reach its bounding
sphere, strongest first. Each light also gets one of the seven slots, so
lights that share an object never share a slot; objects then only load the
lights their slots don't already hold. Negative lights (which darken) and
lights that start off aren't converted; flicker and pulse are recorded for
later.

Creatures and NPCs also get what they move by: their collision box, speeds
and AI packages (actors.py, npcs.py, actorstats.py), and the cell its path
grid (pathgrids.py) and the height of its water.

A placed list of levelled creatures (LEVC: most of what lives in the wild)
becomes one of its creatures (or people: a few lists name some), standing
there. OpenMW picks it when the cell first loads, by the player's level
(CreatureLevList::insertObjectRendering); until Guar's player has one, the
converter does, for a new game's level 1, by dice that fall the same way
for the same place at every build.

Not converted yet: moved references (MVRF), which stay in their original
cell.
"""

from __future__ import annotations

import math
import struct
from dataclasses import dataclass, field

import actors
import actorstats
import anim
import pathgrids
import solids as solidtree
from budget import model_pack_name
from esm import ENCODING, cell_key
from mesh import GMD_FLAG_SKIN, GMD_HEADER, GMD_VERSION_ANIMATED, GMD_VERSION_SKINNED
from pack import normalize
from skin import SKIN_HEADER

GCL_MAGIC = b"GCEL"
GCL_VERSION = 9
# 128 bytes: the fields, the scripted objects', the names', the display
# name's, the actors' and the path grid's offsets, the water's height, the
# solid objects' tree's offset, then a reserved u32
GCL_HEADER = struct.Struct(">4sHHIIII4B4B4Bf3f3f3ffIIIIIIIIIfI4x")
GCL_MODEL = struct.Struct(">IIII")  # name offset, first ref, ref count, reserved
# 3x4 matrix, sphere center and radius, then the light in each of the 8 slots: 80 bytes
GCL_REF = struct.Struct(">12f3ff8H")
# Position, reach, attenuation k0 k1 k2, color, flags, slot: 48 bytes
GCL_LIGHT = struct.Struct(">3ff3f4BHBx12x")
# Each placed object's identity, in the same order: its number in the content
# file that created it, that file's place in the load order, and flags: 8 bytes
GCL_REF_ID = struct.Struct(">IHH")
# Each placed object's ID, in the same order, for scripts naming it
# ("chest_01"->Disable): the ID's hash (name_hash) and its string's offset
GCL_REF_NAME = struct.Struct(">II")
REF_ID_ACTOR = 0x0001  # turns about Z only (creatures, NPCs)
REF_ID_NO_COLLISION = 0x0002  # its triangles don't collide (items; actors, whose box does)
# The placed creatures and NPCs (actors.py): the placed object, flags, its
# Hello setting (greetings.py), how many AI packages it has, then its collision
# box's half extents and its center's offset from the creature's origin, scaled
# as placed but not turned, then the reference's own scale (XSCL; its matrix is
# that times what drawing adds: a creature's scale, an NPC's race proportions),
# its speeds (actorstats.py: walking, running, swimming, flying), what its
# animations' movement is multiplied by, its AI packages' offset, and what its
# speed is multiplied by in the air: 64 bytes. After a u32 count and a reserved
# u32.
GCL_ACTOR = struct.Struct(">IHBB3f3ff4ffIf")
ACTOR_SETTLES = 0x0001  # World::adjustPosition traces it down onto the ground
ACTOR_DEAD = 0x0002  # starts dead: OpenMW turns its collision off once it lies there
# What it can do (ESM::Creature's flags; an NPC walks and swims, on two legs)
ACTOR_BIPED = 0x0004
ACTOR_WALKS = 0x0008
ACTOR_SWIMS = 0x0010
ACTOR_FLIES = 0x0020
ACTOR_NPC = 0x0040  # not a creature: its walk's speed is its own animation's
ACTOR_BOX_TURNS = 0x0080  # its collision box turns with it (RotatingBox)
ACTOR_SPEAKS = 0x0100  # it always has something to say hello with (greetings.py)
ACTOR_ABILITIES = (
    (actorstats.BIPEDAL, ACTOR_BIPED),
    (actorstats.WALKS, ACTOR_WALKS),
    (actorstats.SWIMS, ACTOR_SWIMS),
    (actorstats.FLIES, ACTOR_FLIES),
)
# An AI package (actorstats.Package): its kind, whether it repeats, the
# chances of idle2 to idle9, its hours, how far it wanders, the hour it was
# meant for, where it goes, and offsets of two strings in the file: whom it
# follows or what it uses, and the interior that's in: 36 bytes. An actor's
# are in a row; actors with the same share them.
GCL_PACKAGE = struct.Struct(">BB8BHHH3fII")
NO_LIGHT = 0xFFFF
# A door that leads somewhere: its reference (an index into the refs), where
# it puts the player (position, rotation as DODT has it), flags, lock level,
# and offsets of three strings in the file: the destination interior's name
# ("" outside), the door's name, and the destination's name to show. 44 bytes.
GCL_DOOR = struct.Struct(">I3f3fHHIII")
DOOR_EXTERIOR = 0x0001  # leads outside: the cell is the one the position is in
DOOR_LOCKED = 0x0002  # locked (a lock level, or a key): it won't open
DOOR_SWINGS = 0x0004  # leads nowhere: it swings open (OpenMW turns it 90 degrees)
DOOR_TRAPPED = 0x0008  # actors leave it alone

# A placed object whose record has a script (its local script, OpenMW's
# LocalScripts): its identity (number, file), flags, its index in the drawn
# objects (NO_REF if it isn't drawn: an NPC, a creature), position and
# rotation (DATA), and offsets of two strings in the file: the object's ID
# and its script's ID. 44 bytes.
GCL_SCRIPTED = struct.Struct(">IHHI3f3ffII")  # 48 bytes
NO_REF = 0xFFFFFFFF
# The record types whose objects run local scripts, in the order OpenMW's
# CellStore keeps them (CellStoreTuple), so they're added and run in its
# order: by type, then as the cell lists them.
SCRIPTED_TYPES = (
    "ACTI",
    "ALCH",
    "APPA",
    "ARMO",
    "BOOK",
    "CLOT",
    "CONT",
    "CREA",
    "DOOR",
    "INGR",
    "LIGH",
    "LOCK",
    "MISC",
    "NPC_",
    "PROB",
    "REPA",
    "WEAP",
)

CELL_FLAG_INTERIOR = 0x01
CELL_FLAG_WATER = 0x02
CELL_FLAG_QUASI_EXTERIOR = 0x80


def quasi_exterior(header) -> bool:
    """A cell that behaves like an exterior (Mournhold's squares): the
    flag in its DATA."""
    data = header.first("DATA")
    return (
        data is not None
        and len(data.data) >= 4
        and bool(struct.unpack_from("<I", data.data)[0] & CELL_FLAG_QUASI_EXTERIOR)
    )


GCL_FLAG_INTERIOR = 0x0001
GCL_FLAG_HAS_ENTRANCE = 0x0002  # the start is where OpenMW puts the player (interior_position)
GCL_FLAG_HAS_LIGHTING = 0x0004  # the cell has its own ambient and sunlight (AMBI)
GCL_FLAG_SNOWY = 0x0008  # an exterior whose region's weather has snow or blizzards
GCL_FLAG_WATER = 0x0010  # it has water, at the header's height
GCL_FLAG_QUASI = 0x0020  # an interior that behaves like an exterior (Mournhold's squares)

ACTOR_TYPES = {"CREA", "NPC_"}
# Objects that can be picked up: OpenMW gives them no collision (their
# classes don't insert them into its physics; lights and containers do).
ITEM_TYPES = {
    "ALCH",
    "APPA",
    "ARMO",
    "BOOK",
    "CLOT",
    "INGR",
    "LOCK",
    "MISC",
    "PROB",
    "REPA",
    "WEAP",
}
# Placed objects OpenMW leaves out of the scene (Misc::ResourceHelpers::
# isHiddenMarker): markers for scripts and the editor, with a visible model
# (the green box with a "P" is the prison marker).
HIDDEN_MARKERS = {"prisonmarker", "divinemarker", "templemarker", "northmarker"}

# LHDT flags (components/esm3/loadligh.hpp).
LIGHT_NEGATIVE = 0x0004
LIGHT_OFF_BY_DEFAULT = 0x0020
# OpenMW's light radius multiplier ([Shaders], 1.75 by default): how far a
# light reaches, as a multiple of its radius.
LIGHT_RADIUS_MULT = 1.75
POINT_LIGHT_SLOTS = 7  # GX_LIGHT0-6; GX_LIGHT7 is the cell's sun

# OpenMW brightens dark interiors' ambient light to this relative
# luminance ([Shaders] minimum interior brightness, on by default).
MIN_INTERIOR_BRIGHTNESS = 0.08

CELLS_LIST_NAME = "pack/cells.txt"
EXTERIOR_NAMES_NAME = "pack/extnames.txt"


def name_hash(name: str) -> int:
    """An ID's hash, as the engine's scriptlocals_hash: FNV-1a over its bytes
    with ASCII letters lowercased (IDs match whatever their case)."""
    h = 2166136261
    for b in name.encode(ENCODING, "replace"):
        if 65 <= b <= 90:
            b += 32
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h


@dataclass
class Placed:
    matrix: list[list[float]]  # 3 rows of 4: rotation x scale, then translation
    center: tuple[float, float, float]
    radius: float
    ref_id: tuple[int, int] = (0, 0)  # (load order index of its creating file, number in it)
    obj: str = ""  # its object's ID, as the cell spells it
    actor: bool = False
    npc: bool = False  # an actor, not a creature
    name: str = ""  # an actor's name (FNAM)
    item: bool = False  # can be picked up: no collision (ITEM_TYPES)
    box: tuple | None = None  # an actor's: (half extents, center offset, whether it turns)
    settles: bool = False  # an actor traced down onto the ground (World::adjustPosition)
    dead: bool = False  # an actor that starts dead (no health in its record)
    ref_scale: float = 1.0  # an actor's own scale (XSCL), without what drawing adds
    stats: actorstats.Stats | None = None  # an actor's speeds and AI packages
    stride: float = 1.0  # what an actor's animations' movement is multiplied by
    door: Door | None = None  # a door that leads somewhere
    solid: tuple | None = None  # the box round its collision: lowest and highest corners
    lights: list[int] = field(default_factory=list)  # indices into the cell's lights
    slots: tuple[int, ...] = (NO_LIGHT,) * 8  # the light in each GX slot


@dataclass
class Scripted:
    ref_id: tuple[int, int]  # (load order index of its creating file, number in it)
    obj: str  # the object's ID, as the game spells it
    script: str  # its script's ID
    pos: tuple[float, float, float]
    rot: tuple[float, float, float]
    actor: bool = False
    scale: float = 1.0  # XSCL


@dataclass
class Door:
    teleport: bool  # leads somewhere; else it swings open
    interior: str  # the destination interior's name as the game spells it; "" outside
    position: tuple[float, float, float]
    rotation: tuple[float, float, float]
    lock: int  # 0: not locked
    name: str  # the door's name (FNAM)
    label: str  # the destination's name, as OpenMW shows it ("to ...")
    trapped: bool = False


@dataclass
class Light:
    position: tuple[float, float, float]
    reach: float  # beyond this, the light is left out
    attenuation: tuple[float, float, float]  # constant, linear, quadratic
    color: tuple[int, int, int, int]
    flags: int
    slot: int = 0


@dataclass
class CellFile:
    pack_name: str
    label: str  # the cell's name, or "x,y" for exteriors
    interior: bool
    snowy: bool = False  # an exterior in a region with snow or blizzards
    display_name: str = ""  # the cell's name for scripts (cell_display_name)
    models: dict[str, list[Placed]] = field(default_factory=dict)
    lights: list[Light] = field(default_factory=list)
    skipped: int = 0  # placed objects whose models aren't in the pack
    levelled: int = 0  # creatures and people picked from levelled lists
    scripted: list[Scripted] = field(default_factory=list)  # in OpenMW's order
    start_found: str = ""  # how an interior's start was found (interior_position)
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
    # Rx(-rx) Ry(-ry) Rz(-rz), multiplied out (this runs for every placed
    # object in the game).
    ca, sa = math.cos(-rx), math.sin(-rx)
    cb, sb = math.cos(-ry), math.sin(-ry)
    cc, sc = math.cos(-rz), math.sin(-rz)
    return [
        [cb * cc, -cb * sc, sb],
        [ca * sc + sa * sb * cc, ca * cc - sa * sb * sc, -sa * cb],
        [sa * sc - ca * sb * cc, sa * cc + ca * sb * sc, ca * cb],
    ]


def actor_box_placed(box, matrix) -> tuple:
    """A creature's collision box as placed: its half extents and its
    center's offset from the creature's origin, scaled as its matrix is but
    not turned (the Wii turns it as the creature turns:
    MWPhysics::Actor::getScaledMeshTranslation), and whether it turns at
    all: OpenMW keeps a box that's square and centered with the creature
    aligned with the world. No box: zeros, and not traced."""
    if box is None:
        return (0.0, 0.0, 0.0), (0.0, 0.0, 0.0), False
    (hx, hy, hz), center = box
    scale = math.sqrt(sum(matrix[i][0] ** 2 for i in range(3)))
    ratio = hx / hy if hy else 0.0
    square = center[0] == 0.0 and center[1] == 0.0 and 1.0 / 1.1 <= ratio <= 1.1
    half = (hx * scale, hy * scale, hz * scale)
    return half, tuple(c * scale for c in center), not square


def race_proportions(placed: Placed, proportions, center, radius: float) -> None:
    """An NPC drawn with its race's proportions (Npc::adjustScale, for
    drawing only): sideways by its weight, upwards by its height. Its
    matrix takes them before it turns (actors turn only about z)."""
    weight, height = proportions
    for row in placed.matrix:
        row[0] *= weight
        row[1] *= weight
        row[2] *= height
    cx, cy, cz = center
    placed.center = tuple(m[0] * cx + m[1] * cy + m[2] * cz + m[3] for m in placed.matrix)
    placed.radius = radius * max(abs(weight), abs(height))


def place(pos, rot, scale: float, actor: bool, center, radius: float) -> Placed:
    r = rotation_matrix(rot, actor)
    matrix = [[r[i][0] * scale, r[i][1] * scale, r[i][2] * scale, pos[i]] for i in range(3)]
    cx, cy, cz = center
    world_center = tuple(m[0] * cx + m[1] * cy + m[2] * cz + m[3] for m in matrix)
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


CELL_SIZE = 8192.0  # an exterior cell's side, in units


def _ref_object(ref) -> str:
    return next((s.zstring() for s in ref.subrecords if s.tag == "NAME"), "").lower()


def _door_destination(ref):
    """Where a teleport door leads: (cell key, position, z rotation), or None.
    The cell is DNAM's interior, or else the exterior the position is in."""
    dest = next((s for s in ref.subrecords if s.tag == "DODT"), None)
    if dest is None or len(dest.data) < 24:
        return None
    pos_rot = struct.unpack_from("<6f", dest.data)
    name = next((s.zstring() for s in ref.subrecords if s.tag == "DNAM"), "")
    if name:
        key = ("CELL", "int", name.lower())
    else:
        key = (
            "CELL",
            "ext",
            math.floor(pos_rot[0] / CELL_SIZE),
            math.floor(pos_rot[1] / CELL_SIZE),
        )
    return key, pos_rot[:3], pos_rot[5]


def cell_display_name(world, key: tuple, name: str = "") -> str:
    """A cell's name as OpenMW shows it (World::getCellName): an interior's
    name; an exterior's own name, else its region's, else sDefaultCellname."""
    if key[1] == "int":
        return name or key[2]
    cell = world.cells.get(key)
    if cell is not None:
        own = cell.header.string("NAME") or ""
        if own:
            return own
        region = cell.header.string("RGNN") or ""
        rec = world.get("REGN", region) if region else None
        if rec is not None:  # its name, or its ID if it has none (OpenMW)
            return rec.string("FNAM") or rec.string("NAME") or region
    gmst = world.get("GMST", "sDefaultCellname")
    value = gmst.string("STRV") if gmst is not None else None
    return value if value is not None else "Wilderness"


def door_of(world, ref, obj: str) -> Door:
    """A placed door: where it leads (a teleport door), or that it swings."""
    level_sub = next((s for s in ref.subrecords if s.tag == "FLTV" and len(s.data) >= 4), None)
    level = struct.unpack_from("<i", level_sub.data)[0] if level_sub else 0
    key_id = next((s.zstring() for s in ref.subrecords if s.tag == "KNAM"), "")
    # OpenMW: a key with no lock level is a lock only the key opens.
    lock = min(level, 0xFFFF) if level > 0 else (0xFFFF if key_id else 0)
    trapped = any(s.tag == "TNAM" and s.zstring() for s in ref.subrecords)  # its spell
    rec = world.get("DOOR", obj)
    name = (rec.string("FNAM") if rec is not None else None) or ""
    dest = _door_destination(ref)
    if dest is None:
        return Door(False, "", (0.0, 0.0, 0.0), (0.0, 0.0, 0.0), lock, name, "", trapped)
    key, pos, _yaw = dest
    dodt = next(s for s in ref.subrecords if s.tag == "DODT")
    rot = struct.unpack_from("<6f", dodt.data)[3:6]
    interior = next((s.zstring() for s in ref.subrecords if s.tag == "DNAM"), "")
    label = cell_display_name(world, key, interior)
    return Door(True, interior, pos, rot, lock, name, label, trapped)


# Record types that can be placed in a cell (references name them by ID).
# Others (scripts, dialogue, spells, game settings) can share an object's ID.
PLACEABLE_TYPES = (
    {
        "ACTI",
        "CONT",
        "DOOR",
        "LIGH",
        "STAT",
        "LEVC",
        "LEVI",
    }
    | ACTOR_TYPES
    | ITEM_TYPES
)


def object_kinds(world) -> dict[str, str]:
    """Object ID (lowercase) -> its record type ("DOOR", "STAT", ...), for
    the record types that can be placed."""
    return {
        key[1]: key[0]
        for key in world.records
        if len(key) == 2 and isinstance(key[1], str) and key[0] in PLACEABLE_TYPES
    }


def interior_position(world, name: str, kinds: dict[str, str]):
    """Where OpenMW puts the player going to an interior by name (coc, and a
    new game's start): World::findInteriorPosition. The cell's teleport
    doors are sorted by object ID, then by where they lead; for the first
    whose destination cell has a door leading back into this one, that
    door's destination (any door into this cell, not just the one that
    pairs with it). Failing that, the cell's first static. Unlike OpenMW,
    the hidden markers are left out: the prison marker is a door record,
    and leads the player to where the jailed are put (in the Census office,
    outside the rooms), which no real door does. Returns
    ((x, y, z), z rotation, how it was found), or None."""
    want = ("CELL", "int", name.lower())
    cell = world.cells.get(want)
    if cell is None:
        return None
    live = [r for r in cell.refs.values() if not any(s.tag == "DELE" for s in r.subrecords)]
    doors = []
    for ref in live:
        obj = _ref_object(ref)
        dest = _door_destination(ref) if kinds.get(obj) == "DOOR" else None
        if dest is not None and obj not in HIDDEN_MARKERS:
            doors.append((obj, tuple(str(k) for k in dest[0]), dest[0]))
    doors.sort(key=lambda d: (d[0], d[1]))
    for obj, _label, source_key in doors:
        source = world.cells.get(source_key)
        if source is None:
            continue
        for ref in source.refs.values():
            if any(s.tag == "DELE" for s in ref.subrecords):
                continue
            back = _ref_object(ref)
            if back in HIDDEN_MARKERS:
                continue  # the prison marker is a "door": where the jailed are put
            dest = _door_destination(ref) if kinds.get(back) == "DOOR" else None
            if dest is not None and dest[0] == want:
                where = (
                    source_key[2] if source_key[1] == "int" else f"{source_key[2]},{source_key[3]}"
                )
                return dest[1], dest[2], f"door {back} in {where} (found by door {obj})"
    for ref in live:
        obj = _ref_object(ref)
        data = next((s.data for s in ref.subrecords if s.tag == "DATA" and len(s.data) >= 24), None)
        if kinds.get(obj) == "STAT" and data is not None:
            pos_rot = struct.unpack_from("<6f", data)
            return pos_rot[:3], pos_rot[5], f"no door leads in: the first static, {obj}"
    return None


def object_models(world) -> dict[str, tuple[str, str]]:
    """Object ID (lowercase) -> (its model's pack name, its record type)."""
    out = {}
    for key, (rec, _source) in world.records.items():
        if len(key) != 2 or not isinstance(key[1], str):
            continue
        model = rec.string("MODL")
        if model:
            out[key[1]] = (model_pack_name(model), key[0])
    return out


def placements_by_model(world) -> dict[str, list[tuple[str, bool, object, tuple]]]:
    """Model pack name -> every placed object using it, as (cell label,
    whether the cell is an ordinary interior, reference, position): as
    build_cells finds them, for choosing one (canvas.py)."""
    objects = object_models(world)
    out: dict[str, list] = {}
    for cell in world.cells.values():
        key = cell_key(cell.header)
        if key is None:
            continue
        interior = key[1] == "int"
        label = (cell.header.string("NAME") or "") if interior else f"{key[2]},{key[3]}"
        quasi = quasi_exterior(cell.header)
        for ref_id, ref in cell.refs.items():
            subs = ref.subrecords
            if any(s.tag == "DELE" for s in subs):
                continue
            obj = next((s.zstring() for s in subs if s.tag == "NAME"), "").lower()
            if obj not in objects:
                continue
            pos = next((s.data for s in subs if s.tag == "DATA" and len(s.data) >= 24), None)
            where = struct.unpack_from("<3f", pos) if pos else (0.0, 0.0, 0.0)
            out.setdefault(objects[obj][0], []).append(
                (label, interior and not quasi, ref_id, where)
            )
    return out


def object_scripts(world) -> dict[str, tuple[str, str, str]]:
    """Object ID (lowercase) -> (record type, the ID as spelled, script ID)
    for every object whose record has a script (SCRI)."""
    found = {}
    for key, (rec, _file) in world.records.items():
        if len(key) == 2 and key[0] in SCRIPTED_TYPES and not rec.deleted:
            script = rec.string("SCRI") or ""
            if script:
                found[key[1]] = (key[0], rec.string("NAME") or key[1], script)
    return found


def model_bounds(gmd: bytes) -> tuple[tuple[float, float, float], float]:
    """A .gmd file's bounding sphere, in its own space."""
    fields = GMD_HEADER.unpack_from(gmd)
    return tuple(fields[6:9]), fields[9]


def model_skinned(gmd: bytes) -> bool:
    """Whether a .gmd file has shapes skinned in the NIF: a skin section
    (version 3), or an animated one's flag (version 5: shapes moved by an
    animation have a skin section too, but aren't skinned in the NIF)."""
    fields = GMD_HEADER.unpack_from(gmd)
    return fields[1] == GMD_VERSION_SKINNED or (
        fields[1] == GMD_VERSION_ANIMATED and bool(fields[24] & GMD_FLAG_SKIN)
    )


def model_envelopes(gmd: bytes) -> int:
    """How many matrices a pose of a .gmd file's skeleton has (skin.py)."""
    fields = GMD_HEADER.unpack_from(gmd)
    return SKIN_HEADER.unpack_from(gmd, fields[20])[2] if fields[21] else 0


def model_set(gmd: bytes) -> str:
    """The pack name of the animation set (animset.py) an actor's .gmd file
    moves by, or "" for a model without one."""
    fields = GMD_HEADER.unpack_from(gmd)
    anim_at, anim_size = fields[22], fields[23]
    if fields[1] != GMD_VERSION_ANIMATED or anim_size < anim.ANIM_HEADER.size:
        return ""
    found = anim.unpack_set_ref(gmd[anim_at : anim_at + anim_size], 0)
    return found[0] if found is not None else ""


def light_attenuation(fallback: dict, radius: float, exterior: bool) -> tuple[float, float, float]:
    """OpenMW's SceneUtil::configureLight: constant, linear, and quadratic
    attenuation from Morrowind.ini's [LightAttenuation] values."""
    radius = max(radius, 16.0)  # "The minimum scene light radius is 16 in Morrowind"

    def get(key):
        return fallback.get(f"LightAttenuation_{key}", 0)

    constant = linear = quadratic = 0.0
    if get("UseConstant"):
        constant = max(float(get("ConstantValue")), 0.0)
    if get("UseLinear"):
        method = int(get("LinearMethod"))
        value = max(float(get("LinearValue")), 0.0)
        linear = value if method == 0 else 0.01
        r = radius * max(float(get("LinearRadiusMult")), 0.0)
        if r > 0 and method in (1, 2):
            linear = value / r**method
    if get("UseQuadratic") and (not get("OutQuadInLin") or exterior):
        method = int(get("QuadraticMethod"))
        value = max(float(get("QuadraticValue")), 0.0)
        quadratic = value if method == 0 else 0.01
        r = radius * max(float(get("QuadraticRadiusMult")), 0.0)
        if r > 0 and method in (1, 2):
            quadratic = value / r**method
    if constant == linear == quadratic == 0:
        constant = 1.0
    return (constant, linear, quadratic)


def light_objects(world) -> dict[str, tuple]:
    """LIGH ID (lowercase) -> (radius, color RGBA, flags, model pack name or None)."""
    out = {}
    for key, (rec, _source) in world.records.items():
        if key[0] != "LIGH" or len(key) != 2:
            continue
        data = rec.first("LHDT")
        if data is None or len(data.data) < 24:
            continue
        _weight, _value, _time, radius, r, g, b, a, flags = struct.unpack_from(
            "<fiii4Bi", data.data
        )
        model = rec.string("MODL")
        out[key[1]] = (radius, (r, g, b, a), flags, model_pack_name(model) if model else None)
    return out


def _strength(light: Light, distance: float) -> float:
    """Roughly how much a light adds at a distance, to pick the strongest."""
    k0, k1, k2 = light.attenuation
    falloff = k0 + k1 * distance + k2 * distance * distance
    attenuation = 1.0 if falloff <= 1.0 else 1.0 / falloff
    r, g, b = light.color[:3]
    return attenuation * (0.2126 * r + 0.7152 * g + 0.0722 * b)


def assign_lights(cf: CellFile) -> None:
    """Picks each object's lights, strongest first, and gives every light a
    slot so that no object needs two lights in the same slot."""
    refs = [p for placed in cf.models.values() for p in placed]
    for p in refs:
        found = []
        for i, light in enumerate(cf.lights):
            d = math.dist(light.position, p.center)
            if d < light.reach + p.radius:
                found.append((_strength(light, max(d - p.radius, 0.0)), i))
        found.sort(reverse=True)
        p.lights = [i for _, i in found[:POINT_LIGHT_SLOTS]]

    # Lights that share an object conflict; colour the graph greedily,
    # busiest lights first.
    neighbors: list[set[int]] = [set() for _ in cf.lights]
    for p in refs:
        for i in p.lights:
            neighbors[i].update(j for j in p.lights if j != i)
    for light in cf.lights:
        light.slot = -1
    for i in sorted(range(len(cf.lights)), key=lambda i: -len(neighbors[i])):
        sharing = [0] * POINT_LIGHT_SLOTS  # neighbors already in each slot
        for j in neighbors[i]:
            if cf.lights[j].slot >= 0:
                sharing[cf.lights[j].slot] += 1
        # A free slot if there is one, else the least shared.
        cf.lights[i].slot = sharing.index(min(sharing))

    # Each object's lights by slot; if two want one slot, the stronger
    # (listed first) keeps it.
    for p in refs:
        slots = [NO_LIGHT] * 8
        for i in p.lights:
            if slots[cf.lights[i].slot] == NO_LIGHT:
                slots[cf.lights[i].slot] = i
        p.slots = tuple(slots)
    # Objects with the same lights next to each other: fewer reloads.
    for placed in cf.models.values():
        placed.sort(key=lambda p: p.slots)


def region_weather(world, region: str) -> bytes | None:
    """A region's weather chances (WEAT: clear, cloudy, foggy, overcast,
    rain, thunder, ash, blight, then Bloodmoon's snow and blizzard), or None."""
    found = world.records.get(("REGN", region.lower()))
    weat = found[0].first("WEAT") if found else None
    return weat.data if weat is not None else None


def snowy_regions(world) -> set[str]:
    """Regions (lowercase IDs) whose weather includes snow or blizzards:
    Solstheim's. A REGN's WEAT gives a chance for each weather type, ten in
    Bloodmoon (the last two snow and blizzard), eight before it."""
    out = set()
    for key, (rec, _source) in world.records.items():
        if len(key) != 2 or key[0] != "REGN":
            continue
        weat = rec.first("WEAT")
        if weat is not None and len(weat.data) >= 10 and (weat.data[8] or weat.data[9]):
            out.add(key[1])
    return out


def build_cells(
    world,
    bounds: dict[str, tuple],
    attach_points: dict[str, tuple] | None = None,
    fallback: dict | None = None,
    models_for: dict[tuple[str, object], str] | None = None,
    skinned: set[str] | None = None,
    creatures=None,
    animated: set[str] | None = None,
    npcs=None,
    solids: dict[str, tuple] | None = None,
) -> list[CellFile]:
    """bounds: model pack name -> its bounding sphere, for every model in
    the pack. attach_points: model pack name -> its AttachLight node, for
    models that have one (lights hang there). fallback: Morrowind.ini's
    values (ini.load), for light attenuation. models_for: (cell label,
    reference) -> a model to draw that one placed object with instead of
    its own (canvas.py's). skinned: the pack's skinned models; actors
    using one are left out (drawn, they'd stand frozen in their bind
    pose), unless it's in animated: models with an animation set
    (animset.py). creatures: actors.Creatures, what each creature is drawn
    with, its record's scale (which multiplies its reference's), its
    collision box, speeds and AI. npcs: npcs.Npcs, each NPC's look (a model
    of its own, pack build's), race proportions, and the same. solids: model
    pack name -> the box round its collision (solids.model_box), for those
    that have any."""
    from ini_keys import DEFAULTS

    attach_points = attach_points or {}
    models_for = models_for or {}
    skinned = skinned or set()
    animated = animated or set()
    solids = solids or {}
    grids = pathgrids.grids(world)
    fallback = fallback if fallback is not None else DEFAULTS
    objects = object_models(world)
    scripts_of = object_scripts(world)
    type_order = {t: i for i, t in enumerate(SCRIPTED_TYPES)}
    light_ids = light_objects(world)
    kinds = object_kinds(world)
    snowy = snowy_regions(world)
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
        cf.display_name = cell_display_name(world, key, name)
        water = actors.cell_water(cell.header)
        for ref_id, ref in cell.refs.items():
            subs = ref.subrecords
            if any(s.tag == "DELE" for s in subs):
                continue
            spelled_obj = next((s.zstring() for s in subs if s.tag == "NAME"), "")
            obj = spelled_obj.lower()
            picked = actorstats.placed_creature(world, ref_id, obj)
            if picked != obj:
                known = (("CREA", creatures), ("NPC_", npcs))
                rec = next(
                    (world.get(k, picked) for k, v in known if v and picked in v.by_id), None
                )
                if rec is None:
                    continue  # nobody this time
                obj, spelled_obj = picked, rec.string("NAME") or picked
                cf.levelled += 1
            if obj in scripts_of:
                data = next((s.data for s in subs if s.tag == "DATA" and len(s.data) >= 24), None)
                if data is not None:
                    kind_, spelled, script = scripts_of[obj]
                    pos_rot = struct.unpack_from("<6f", data)
                    xscl = next(
                        (s.data for s in subs if s.tag == "XSCL" and len(s.data) >= 4), None
                    )
                    cf.scripted.append(
                        Scripted(
                            ref_id,
                            spelled,
                            script,
                            pos_rot[:3],
                            pos_rot[3:],
                            kind_ in ACTOR_TYPES,
                            struct.unpack_from("<f", xscl)[0] if xscl else 1.0,
                        )
                    )
            if obj in HIDDEN_MARKERS:
                continue
            npc = npcs.by_id.get(obj) if npcs is not None else None
            if obj not in objects and obj not in light_ids and npc is None:
                continue  # no model: leveled lists, markers, sounds
            data = next((s.data for s in subs if s.tag == "DATA" and len(s.data) >= 24), None)
            if data is None:
                continue
            pos_rot = struct.unpack_from("<6f", data)
            scale_sub = next((s.data for s in subs if s.tag == "XSCL" and len(s.data) >= 4), None)
            scale = struct.unpack_from("<f", scale_sub)[0] if scale_sub else 1.0
            ref_scale = scale
            creature = creatures is not None and obj in creatures.by_id
            if creature:
                scale *= creatures.by_id[obj].scale  # Creature::adjustScale
            if obj in light_ids:
                light_radius, color, flags, light_model = light_ids[obj]
                if not flags & (LIGHT_NEGATIVE | LIGHT_OFF_BY_DEFAULT):
                    # The light hangs at the model's AttachLight node, or its origin.
                    at = attach_points.get(light_model, (0.0, 0.0, 0.0))
                    m = place(pos_rot[:3], pos_rot[3:], scale, False, at, 0.0).center
                    cf.lights.append(
                        Light(
                            m,
                            max(light_radius, 16) * LIGHT_RADIUS_MULT,
                            light_attenuation(fallback, light_radius, not interior),
                            color,
                            flags,
                        )
                    )
            if npc is not None:
                model, kind = npc.look.pack_name(), "NPC_"
            elif obj not in objects:
                continue  # a light without a model
            else:
                model, kind = objects[obj]
            if creature:
                model = creatures.pack_name(obj)
            model = models_for.get((cf.label, ref_id), model)
            actor = kind in ACTOR_TYPES
            if model not in bounds or (actor and model in skinned and model not in animated):
                cf.skipped += 1
                continue
            center, radius = bounds[model]
            placed = place(pos_rot[:3], pos_rot[3:], scale, actor, center, radius)
            placed.ref_id = ref_id
            placed.obj = spelled_obj
            placed.actor = actor
            placed.item = kind in ITEM_TYPES
            placed.ref_scale = ref_scale
            if actor:
                rec = world.get(kind, obj)
                placed.name = (rec.string("FNAM") if rec is not None else None) or ""
            if kind == "DOOR":
                placed.door = door_of(world, ref, obj)
            if not actor and not placed.item:
                if model in solids:
                    placed.solid = solidtree.placed_box(placed.matrix, solids[model])
                elif placed.door is not None:
                    placed.solid = solidtree.sphere_box(placed.center, placed.radius)
            if creature:
                placed.box = actor_box_placed(creatures.box(obj), placed.matrix)
                placed.settles = creatures.settles(obj, pos_rot[2], ref_scale, water)
                placed.dead = creatures.by_id[obj].dead
                placed.stats = creatures.stats[obj]
                placed.stride = ref_scale  # not the record's scale: CharacterController::update
            if npc is not None:
                placed.npc = True
                placed.box = actor_box_placed(npcs.box(obj), placed.matrix)
                placed.settles = npcs.settles(obj, pos_rot[2], ref_scale, water)
                placed.dead = npc.dead
                placed.stats = npcs.stats[obj]
                placed.stride = ref_scale * npc.scale[0]  # and the race's weight
                race_proportions(placed, npc.scale, center, radius * scale)
            cf.models.setdefault(model, []).append(placed)
        # OpenMW's order: by type, then as the cell lists them (stable sort)
        cf.scripted.sort(key=lambda s: type_order[scripts_of[s.obj.lower()][0]])
        assign_lights(cf)
        region = (cell.header.string("RGNN") or "").lower()
        cf.snowy = not interior and region in snowy
        entrance = interior_position(world, name, kinds) if interior else None
        cf.start_found = entrance[2] if entrance else ""
        cf.data = write_gcl(
            cell.header,
            cf,
            entrance[:2] if entrance else None,
            snowy=cf.snowy,
            water=water,
            grid=grids.get(key[1:]),
        )
        out.append(cf)
    return out


def write_gcl(
    header, cf: CellFile, entrance, snowy: bool = False, water: float | None = None, grid=None
) -> bytes:
    """The cell's file. water: its height, or None; grid: its path grid
    (pathgrids.PathGrid), or None."""
    flags = GCL_FLAG_INTERIOR if cf.interior else 0
    if water is not None:
        flags |= GCL_FLAG_WATER
    if snowy:
        flags |= GCL_FLAG_SNOWY
    if cf.interior and quasi_exterior(header):
        flags |= GCL_FLAG_QUASI
    ambient = sunlight = fog = (0, 0, 0, 255)
    fog_density = 0.0
    ambi = header.first("AMBI")
    if ambi is not None and len(ambi.data) >= 16:
        a, s, f, fog_density = struct.unpack_from("<IIIf", ambi.data)
        ambient, sunlight, fog = _color(a), _color(s), _color(f)
        if cf.interior and not quasi_exterior(header):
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
        body += GCL_REF.pack(*(v for row in p.matrix for v in row), *p.center, p.radius, *p.slots)
    lights_offset = GCL_HEADER.size + len(body)
    for light in cf.lights:
        body += GCL_LIGHT.pack(
            *light.position, light.reach, *light.attenuation, *light.color, light.flags, light.slot
        )
    ids_offset = GCL_HEADER.size + len(body)
    for p in refs:
        ref_flags = (REF_ID_ACTOR if p.actor else 0) | (
            REF_ID_NO_COLLISION if p.item or p.actor else 0
        )
        body += GCL_REF_ID.pack(p.ref_id[1], p.ref_id[0], ref_flags)

    doors = [(i, p.door) for i, p in enumerate(refs) if p.door is not None]
    doors_offset = 0
    if doors:
        doors_offset = GCL_HEADER.size + len(body)
        strings_at = doors_offset + 8 + GCL_DOOR.size * len(doors)
        strings = bytearray()

        def string(text: str) -> int:
            at = strings_at + len(strings)
            strings.extend(text.encode(ENCODING, "replace") + b"\0")
            return at

        body += struct.pack(">II", len(doors), 0)
        for index, d in doors:
            if d.teleport:
                door_flags = 0 if d.interior else DOOR_EXTERIOR
            else:
                door_flags = DOOR_SWINGS
            door_flags |= DOOR_LOCKED if d.lock else 0
            door_flags |= DOOR_TRAPPED if d.trapped else 0
            body += GCL_DOOR.pack(
                index,
                *d.position,
                *d.rotation,
                door_flags,
                d.lock,
                string(d.interior),
                string(d.name),
                string(d.label),
            )
        body += strings

    # The objects with local scripts, then their strings.
    scripts_offset = 0
    if cf.scripted:
        body += bytes(-(GCL_HEADER.size + len(body)) % 4)
        scripts_offset = GCL_HEADER.size + len(body)
        strings_at = scripts_offset + 8 + GCL_SCRIPTED.size * len(cf.scripted)
        strings = bytearray()
        seen: dict[str, int] = {}

        def text(value: str) -> int:
            if value not in seen:
                seen[value] = strings_at + len(strings)
                strings.extend(value.encode(ENCODING, "replace") + b"\0")
            return seen[value]

        index_of = {p.ref_id: i for i, p in enumerate(refs)}
        body += struct.pack(">II", len(cf.scripted), 0)
        for s in cf.scripted:
            body += GCL_SCRIPTED.pack(
                s.ref_id[1],
                s.ref_id[0],
                REF_ID_ACTOR if s.actor else 0,
                index_of.get(s.ref_id, NO_REF),
                *s.pos,
                *s.rot,
                s.scale,
                text(s.obj),
                text(s.script),
            )
        body += strings

    # Every placed object's ID, for scripts that name one, then the IDs.
    names_offset = 0
    if refs:
        body += bytes(-(GCL_HEADER.size + len(body)) % 4)
        names_offset = GCL_HEADER.size + len(body)
        strings_at = names_offset + GCL_REF_NAME.size * len(refs)
        strings = bytearray()
        seen = {}
        for p in refs:
            if p.obj not in seen:
                seen[p.obj] = strings_at + len(strings)
                strings.extend(p.obj.encode(ENCODING, "replace") + b"\0")
            body += GCL_REF_NAME.pack(name_hash(p.obj), seen[p.obj])
        body += strings

    # The placed creatures and NPCs, then their AI packages and those' strings.
    actors_offset = 0
    placed_actors = [(i, p) for i, p in enumerate(refs) if p.box is not None]
    if placed_actors:
        body += bytes(-(GCL_HEADER.size + len(body)) % 4)
        actors_offset = GCL_HEADER.size + len(body)
        packages_at = actors_offset + 8 + GCL_ACTOR.size * len(placed_actors)
        lists: dict[tuple, int] = {}  # each different list of packages -> its first
        rows = []
        for i, p in placed_actors:
            half, offset, turns = p.box
            stats = p.stats or actorstats.Stats(0.0, 0.0, 0.0, 0.0, 0, ())
            flags_ = (ACTOR_SETTLES if p.settles else 0) | (ACTOR_DEAD if p.dead else 0)
            flags_ |= (ACTOR_NPC if p.npc else 0) | (ACTOR_BOX_TURNS if turns else 0)
            for has, flag in ACTOR_ABILITIES:
                flags_ |= flag if stats.flags & has else 0
            flags_ |= ACTOR_SPEAKS if stats.speaks else 0
            first = 0
            if stats.packages:
                if stats.packages not in lists:
                    lists[stats.packages] = sum(len(k) for k in lists)
                first = packages_at + GCL_PACKAGE.size * lists[stats.packages]
            speeds = (stats.walk, stats.run, stats.swim, stats.fly)
            rows.append(
                GCL_ACTOR.pack(
                    i, flags_, min(stats.hello, 255), len(stats.packages), *half, *offset,
                    p.ref_scale, *speeds, p.stride, first, stats.fall,
                )
            )  # fmt: skip
        every = [package for packages in lists for package in packages]
        strings_at = packages_at + GCL_PACKAGE.size * len(every)
        strings = bytearray()
        seen = {}

        def text(value: str) -> int:
            if value not in seen:
                seen[value] = strings_at + len(strings)
                strings.extend(value.encode(ENCODING, "replace") + b"\0")
            return seen[value]

        packed = b"".join(
            GCL_PACKAGE.pack(
                a.kind, a.repeats, *a.idles, a.duration, a.distance, a.time, *a.position,
                text(a.target) if a.target else 0, text(a.cell) if a.cell else 0,
            )
            for a in every
        )  # fmt: skip
        names = [text(p.name) for _i, p in placed_actors]
        strings += bytes(-(strings_at + len(strings)) % 4)
        names_at = strings_at + len(strings)
        body += struct.pack(">II", len(placed_actors), names_at) + b"".join(rows)
        body += packed + strings + struct.pack(f">{len(names)}I", *names)

    # The path grid they walk along.
    grid_offset = 0
    if grid is not None and placed_actors:
        body += bytes(-(GCL_HEADER.size + len(body)) % 4)
        grid_offset = GCL_HEADER.size + len(body)
        body += pathgrids.pack_grid(grid)

    # The tree of its solid objects.
    body += bytes(-(GCL_HEADER.size + len(body)) % 32)
    solids_offset = GCL_HEADER.size + len(body)
    in_models = [m for m, placed in enumerate(cf.models.values()) for _ in placed]
    tree = solidtree.pack_tree(
        [
            solidtree.Solid(i, in_models[i], *p.solid)
            for i, p in enumerate(refs)
            if p.solid is not None
        ],
        solids_offset,
    )
    body += tree

    # The cell's name for scripts (GetPCCell), NUL-terminated.
    display_name_offset = GCL_HEADER.size + len(body)
    body += cf.display_name.encode(ENCODING, "replace") + b"\0"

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
        len(cf.lights),
        lights_offset,
        ids_offset,
        doors_offset,
        scripts_offset,
        names_offset,
        display_name_offset,
        actors_offset,
        grid_offset,
        water if water is not None else 0.0,
        solids_offset if tree else 0,
    )
    return head + bytes(body)


def _package(data: bytes, first: int, k: int) -> actorstats.Package:
    p = GCL_PACKAGE.unpack_from(data, first + GCL_PACKAGE.size * k)

    def text(at: int) -> str:
        return data[at : data.index(b"\0", at)].decode(ENCODING) if at else ""

    return actorstats.Package(
        kind=p[0], repeats=bool(p[1]), idles=p[2:10], duration=p[10], distance=p[11], time=p[12],
        position=p[13:16], target=text(p[16]), cell=text(p[17]),
    )  # fmt: skip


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
    light_count, lights_offset = f[30], f[31]
    lights = [
        GCL_LIGHT.unpack_from(data, lights_offset + GCL_LIGHT.size * i) for i in range(light_count)
    ]
    ids = [GCL_REF_ID.unpack_from(data, f[32] + GCL_REF_ID.size * i) for i in range(ref_count)]
    doors = []
    if f[33]:
        count = struct.unpack_from(">I", data, f[33])[0]

        def string(at):
            return data[at : data.index(b"\0", at)].decode(ENCODING)

        for i in range(count):
            d = GCL_DOOR.unpack_from(data, f[33] + 8 + GCL_DOOR.size * i)
            doors.append(
                {
                    "ref": d[0],
                    "position": d[1:4],
                    "rotation": d[4:7],
                    "flags": d[7],
                    "lock": d[8],
                    "interior": string(d[9]),
                    "name": string(d[10]),
                    "label": string(d[11]),
                }
            )
    scripted = []
    if f[34]:
        count = struct.unpack_from(">I", data, f[34])[0]

        def name(at):
            return data[at : data.index(b"\0", at)].decode(ENCODING)

        for i in range(count):
            s = GCL_SCRIPTED.unpack_from(data, f[34] + 8 + GCL_SCRIPTED.size * i)
            scripted.append(
                {
                    "ref_id": (s[0], s[1]),
                    "flags": s[2],
                    "ref": s[3],
                    "pos": s[4:7],
                    "rot": s[7:10],
                    "scale": s[10],
                    "object": name(s[11]),
                    "script": name(s[12]),
                }
            )
    actors = []
    if f[37]:
        count = struct.unpack_from(">I", data, f[37])[0]
        for i in range(count):
            a = GCL_ACTOR.unpack_from(data, f[37] + 8 + GCL_ACTOR.size * i)
            actors.append(
                {
                    "ref": a[0],
                    "flags": a[1],
                    "hello": a[2],
                    "half": a[4:7],
                    "offset": a[7:10],
                    "scale": a[10],
                    "speeds": a[11:15],  # walking, running, swimming, flying
                    "stride": a[15],
                    "fall": a[17],
                    "packages": [_package(data, a[16], k) for k in range(a[3])],
                }
            )
    names = []
    if f[35]:
        for i in range(ref_count):
            h, at = GCL_REF_NAME.unpack_from(data, f[35] + GCL_REF_NAME.size * i)
            names.append((h, data[at : data.index(b"\0", at)].decode(ENCODING)))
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
        "lights": lights,
        "ids": ids,  # (number, file, flags) for each of refs
        "doors": doors,
        "scripted": scripted,  # objects with local scripts, in OpenMW's order
        "actors": actors,  # placed creatures and NPCs
        "grid": pathgrids.unpack_grid(data, f[38]) if f[38] else None,
        "water": f[39] if f[2] & GCL_FLAG_WATER else None,
        "solids": solidtree.unpack_tree(data, f[40]) if f[40] else None,
        "names": names,  # (hash, object ID) for each of refs
        "display_name": (
            data[f[36] : data.index(b"\0", f[36])].decode(ENCODING) if f[36] else ""
        ),  # the cell's name for scripts (GetPCCell)
    }


def exterior_names(world, cells: list[CellFile]) -> bytes:
    """pack/extnames.txt: the names scripts see (GetPCCell) outside, in the
    exterior cells that get no cell file (only land or sea there): a line
    "default", a tab and sDefaultCellname, for any cell not listed; then x,
    a tab, y, a tab and its name (its region's), for each such cell whose
    name isn't the default."""
    written = {c.label for c in cells if not c.interior}
    default = cell_display_name(world, ("CELL", "ext", None, None))  # in no region
    lines = []
    for cell in world.cells.values():
        key = cell_key(cell.header)
        if key is None or key[1] != "ext" or f"{key[2]},{key[3]}" in written:
            continue
        name = cell_display_name(world, key)
        if name != default:
            lines.append(
                f"{key[2]}\t{key[3]}\t".encode() + name.encode(ENCODING, "replace") + b"\n"
            )
    head = b"default\t" + default.encode(ENCODING, "replace") + b"\n"
    return head + b"".join(sorted(lines))


def cells_list(cells: list[CellFile]) -> bytes:
    """pack/cells.txt: one cell per line, "int" or "ext", a tab, the pack
    name, a tab, and the name the console's coc takes (interiors) or x,y.
    The cells written: those with something to draw or a script to run."""
    lines = sorted(
        (b"int" if c.interior else b"ext")
        + b"\t"
        + c.pack_name.encode("latin-1")
        + b"\t"
        + c.label.encode(ENCODING, "replace")
        + b"\n"
        for c in cells
        if c.models or c.scripted
    )
    return b"".join(lines)

"""Skinned shapes for the Wii's matrix palette (docs/formats.md, ".gmd",
"Skin section").

OpenMW skins on the CPU (components/sceneutil/riggeometry.cpp): each vertex
is moved by the weighted sum of its bones' matrices, each bone's being
`post * world * to_bone` in column-vector terms: the bone's place in the
skeleton (world), after the NiSkinData's own skin-to-bone transform for that
bone (to_bone), and the NiSkinData's overall transform after both (post).

The Wii's GPU can move each vertex by one of ten matrices loaded for a draw
(GX_VA_PTNMTXIDX, GX_PNMTX0-9). The sum of weighted matrices is itself a
matrix, so each distinct combination of bones and weights (an "envelope")
is one matrix the Wii blends on the CPU per frame, and each vertex names
its envelope: the same result as OpenMW's, at a few hundred matrix blends
per model instead of a transform per vertex. Triangles are grouped so each
batch needs at most ten envelopes.

Weights are rounded to eighths and a vertex keeps its four strongest bones
(Morrowind's have at most five, mostly one or two): fewer envelopes, so
fewer batches (a body's chest: 85 combinations exactly, 65 at eighths; 26
batches at most ten, 13 grouped by shared envelopes). A deviation for the
Wii, recorded in docs/status.md.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass, field

from nif import NifFile, Record

WEIGHT_STEPS = 8  # weights in eighths
MAX_INFLUENCES = 4  # bones a vertex keeps
PALETTE_SIZE = 10  # GX_PNMTX0 to GX_PNMTX9
WEIGHT_UNIT = 256  # what a whole weight is in the file
# What the Wii holds for one model (SKINPOSE_MAX_* in include/scene/skinpose.h).
MAX_BONES = 128
MAX_BINDINGS = 256
MAX_ENVELOPES = 512

SKIN_HEADER = struct.Struct(">HHHHIIIII4x")  # 32 bytes
SKIN_BONE = struct.Struct(">hH12f")  # 52 bytes: parent, name offset, local 3x4
SKIN_BINDING = struct.Struct(">H2x12f12f")  # 100 bytes: bone, to_bone 3x4, post 3x4
SKIN_ENVELOPE = struct.Struct(">B3x8H")  # 20 bytes: count, 4 x (binding, weight)
SKIN_PALETTE = struct.Struct(">Bx10H2x")  # 24 bytes: count, 10 envelopes


@dataclass
class ShapeSkin:
    """A skinned shape's link to the model's skeleton."""

    bones: list[int]  # into the model's SkinBones, one per NiSkinInstance bone
    to_bone: list  # Transform per bone: NiSkinData's skin-to-bone
    post: object  # Transform: NiSkinData's own, applied after
    influences: list[list[tuple[int, float]]]  # per vertex: (bone k, weight)


@dataclass
class SkinBones:
    """The skeleton nodes a model's skins use, with every ancestor, parents
    first: what the Wii poses."""

    node_parents: dict[int, int]  # record -> its parent record (parent_records)
    names: list[str] = field(default_factory=list)
    parents: list[int] = field(default_factory=list)
    local: list = field(default_factory=list)  # Transform each, relative to its parent
    by_record: dict[int, int] = field(default_factory=dict)

    def add(self, nif: NifFile, index: int, local_of) -> int:
        """The bone for node record index, adding it and its ancestors.
        ValueError if a node is its own ancestor (a damaged file)."""
        chain = []  # index, then its ancestors not added yet
        at = index
        while at is not None and at not in self.by_record:
            if at in chain:
                raise ValueError("a node is its own ancestor")
            chain.append(at)
            at = self.node_parents.get(at)
        parent = self.by_record[at] if at is not None else -1
        for record in reversed(chain):
            rec = nif.get(record)
            self.by_record[record] = len(self.names)
            self.names.append(rec.name)
            self.parents.append(parent)
            self.local.append(local_of(rec))
            parent = self.by_record[record]
        return self.by_record[index]

    def world(self) -> list:
        out = []
        for local, parent in zip(self.local, self.parents):
            out.append(out[parent].then(local) if parent >= 0 else local)
        return out


def parent_records(nif: NifFile) -> dict[int, int]:
    """Each node record's parent record (the first that lists it)."""
    parents: dict[int, int] = {}
    for i, rec in enumerate(nif.records):
        for child in getattr(rec, "children", ()) or ():
            if child >= 0 and child not in parents:
                parents[child] = i
    return parents


def shape_skin(
    nif: NifFile, shape: Record, vertex_count: int, bones: SkinBones, local_of, transform_of
) -> ShapeSkin | None:
    """The skin of a shape with an NiSkinInstance, or None if its data is
    missing, isn't a skin's, or doesn't match its bones."""

    def record(link) -> Record | None:  # None for a link outside the file, too
        return nif.records[link] if isinstance(link, int) and 0 <= link < len(nif.records) else None

    instance = record(shape.skin)
    if instance is None or instance.type != "NiSkinInstance":
        return None
    data = record(getattr(instance, "data", -1))
    if data is None or data.type != "NiSkinData" or len(data.bones) != len(instance.bones):
        return None
    for b in instance.bones:  # each a node (an NiAVObject: flags and a transform)
        if not (hasattr(record(b), "flags") and hasattr(record(b), "translation")):
            return None
    influences: list[list[tuple[int, float]]] = [[] for _ in range(vertex_count)]
    for k, bone in enumerate(data.bones):
        for vertex, weight in bone["weights"]:
            if vertex < vertex_count and weight > 0.0:
                influences[vertex].append((k, weight))
    try:
        bone_ids = [bones.add(nif, b, local_of) for b in instance.bones]
    except ValueError:
        return None
    return ShapeSkin(
        bones=bone_ids,
        to_bone=[transform_of(b["rotation"], b["translation"], b["scale"]) for b in data.bones],
        post=transform_of(data.rotation, data.translation, data.scale),
        influences=influences,
    )


def quantize(influences: list[tuple[int, float]]) -> tuple[tuple[int, int], ...]:
    """A vertex's bones and weights in eighths, the strongest four, summing
    to WEIGHT_STEPS, as (bone k, steps) sorted by bone. A vertex with no
    weights gets the empty tuple: its matrix sums nothing, so it collapses
    to the origin, as in OpenMW (whose sum starts from zero too)."""
    strongest = sorted(influences, key=lambda bw: -bw[1])[:MAX_INFLUENCES]
    total = sum(w for _, w in strongest)
    if total <= 0.0:
        return ()
    steps = [(k, round(w / total * WEIGHT_STEPS)) for k, w in strongest]
    steps = [(k, s) for k, s in steps if s > 0] or [(strongest[0][0], WEIGHT_STEPS)]
    short = WEIGHT_STEPS - sum(s for _, s in steps)
    if short:  # rounding left it off: the strongest takes the difference
        k, s = steps[0]
        steps[0] = (k, s + short)
    return tuple(sorted(steps))


def group_triangles(
    corner_envelopes: list[tuple[int, int, int]], limit: int = PALETTE_SIZE
) -> list[list[int]]:
    """Splits triangles (each as its three corners' envelopes) into groups
    needing at most limit envelopes each: a group starts with the first
    triangle left and keeps taking the one adding the fewest new envelopes,
    while they fit. Returns each group's triangle indices, in order."""
    needs = [frozenset(t) for t in corner_envelopes]
    left = list(range(len(needs)))
    groups = []
    while left:
        have = set(needs[left[0]])
        taken = [left[0]]
        rest = left[1:]
        while rest:
            best, best_new = None, None
            for k in rest:
                new = len(needs[k] - have)
                if len(have) + new <= limit and (best_new is None or new < best_new):
                    best, best_new = k, new
                    if new == 0:
                        break
            if best is None:
                break
            have |= needs[best]
            taken.append(best)
            rest.remove(best)
        groups.append(sorted(taken))
        left = rest
    return groups


def matrix_3x4(t) -> list[float]:
    """A Transform as a row-major 3x4 matrix (rotation times scale, then
    translation): libogc's Mtx."""
    r, s, tr = t.rotation, t.scale, t.translation
    return [
        r[0] * s, r[1] * s, r[2] * s, tr[0],
        r[3] * s, r[4] * s, r[5] * s, tr[1],
        r[6] * s, r[7] * s, r[8] * s, tr[2],
    ]  # fmt: skip


@dataclass
class SkinSection:
    bones: SkinBones
    bindings: list[tuple[int, object, object]]  # (bone, to_bone, post)
    envelopes: list[tuple[tuple[int, int], ...]]  # (binding, steps) each
    palettes: list[list[int]]  # per batch: its envelopes (empty: not skinned)


def pack_skin(section: SkinSection) -> bytes:
    """The skin section, big-endian; offsets from its start."""
    names = bytearray()
    bones = bytearray()
    for name, parent, local in zip(section.bones.names, section.bones.parents, section.bones.local):
        at = len(names)
        names += name.encode("latin-1", "replace") + b"\0"
        bones += SKIN_BONE.pack(parent, at, *matrix_3x4(local))
    bindings = b"".join(
        SKIN_BINDING.pack(bone, *matrix_3x4(to_bone), *matrix_3x4(post))
        for bone, to_bone, post in section.bindings
    )
    envelopes = bytearray()
    for env in section.envelopes:
        flat = []
        for binding, steps in env:
            flat += [binding, steps * WEIGHT_UNIT // WEIGHT_STEPS]
        flat += [0] * (8 - len(flat))
        envelopes += SKIN_ENVELOPE.pack(len(env), *flat)
    palettes = b"".join(
        SKIN_PALETTE.pack(len(p), *(list(p) + [0] * (PALETTE_SIZE - len(p))))
        for p in section.palettes
    )
    out = bytearray(SKIN_HEADER.size)
    offsets = []
    for part in (bones, bindings, envelopes, palettes, names):
        out += bytes(-len(out) % 4)
        offsets.append(len(out))
        out += part
    out += bytes(-len(out) % 32)
    out[: SKIN_HEADER.size] = SKIN_HEADER.pack(
        len(section.bones.names),
        len(section.bindings),
        len(section.envelopes),
        len(section.palettes),
        *offsets,
    )
    return bytes(out)


def unpack_skin(data: bytes) -> dict:
    """The skin section back, for tests and reports: lists of plain values.
    ValueError (or struct.error) if it's damaged: checked as the Wii checks
    it (scene/skinpose.c's skinpose_view)."""
    counts = SKIN_HEADER.unpack_from(data)
    n_bones, n_bindings, n_envelopes, n_palettes = counts[:4]
    bones_at, bindings_at, envelopes_at, palettes_at, names_at = counts[4:9]
    for at, n, item in (
        (bones_at, n_bones, SKIN_BONE.size),
        (bindings_at, n_bindings, SKIN_BINDING.size),
        (envelopes_at, n_envelopes, SKIN_ENVELOPE.size),
        (palettes_at, n_palettes, SKIN_PALETTE.size),
    ):
        if at % 4 or at + n * item > len(data):
            raise ValueError("an array is outside the skin section")
    if n_bones > MAX_BONES or n_bindings > MAX_BINDINGS or n_envelopes > MAX_ENVELOPES:
        raise ValueError("more bones, bindings or envelopes than the Wii holds")

    def name(offset: int) -> str:
        start = names_at + offset
        return data[start : data.index(b"\0", start)].decode("latin-1")  # ValueError if unended

    bones = []
    for i in range(n_bones):
        parent, at, *m = SKIN_BONE.unpack_from(data, bones_at + SKIN_BONE.size * i)
        if not -1 <= parent < i:
            raise ValueError("a bone's parent doesn't come before it")
        bones.append({"name": name(at), "parent": parent, "local": m})
    bindings = []
    for i in range(n_bindings):
        bone, *m = SKIN_BINDING.unpack_from(data, bindings_at + SKIN_BINDING.size * i)
        if bone >= n_bones:
            raise ValueError("a binding's bone isn't listed")
        bindings.append({"bone": bone, "to_bone": m[:12], "post": m[12:]})
    envelopes = []
    for i in range(n_envelopes):
        count, *flat = SKIN_ENVELOPE.unpack_from(data, envelopes_at + SKIN_ENVELOPE.size * i)
        if count > MAX_INFLUENCES or any(flat[2 * k] >= n_bindings for k in range(count)):
            raise ValueError("an envelope's bindings aren't listed")
        envelopes.append([(flat[2 * k], flat[2 * k + 1]) for k in range(count)])
    palettes = []
    for i in range(n_palettes):
        count, *ids = SKIN_PALETTE.unpack_from(data, palettes_at + SKIN_PALETTE.size * i)
        if count > PALETTE_SIZE or any(e >= n_envelopes for e in ids[:count]):
            raise ValueError("a palette's envelopes aren't listed")
        palettes.append(ids[:count])
    return {"bones": bones, "bindings": bindings, "envelopes": envelopes, "palettes": palettes}


def mat_mul(a: list[float], b: list[float]) -> list[float]:
    """3x4 times 3x4 (as affine 4x4s)."""
    out = []
    for i in range(3):
        row = a[4 * i : 4 * i + 4]
        for j in range(4):
            v = sum(row[k] * b[4 * k + j] for k in range(3))
            out.append(v + (row[3] if j == 3 else 0.0))
    return out


def envelope_matrices(section: dict, locals_=None) -> list[list[float]]:
    """Each envelope's matrix in the rest pose (or with these bone locals,
    anim.py's), as the Wii works them out (scene/model.c): bones' world from
    their locals, each binding's post * world * to_bone, then the weighted
    sums."""
    if locals_ is None:
        locals_ = [bone["local"] for bone in section["bones"]]
    world: list[list[float]] = []
    for bone, local in zip(section["bones"], locals_):
        p = bone["parent"]
        world.append(mat_mul(world[p], local) if p >= 0 else local)
    binding = [
        mat_mul(b["post"], mat_mul(world[b["bone"]], b["to_bone"])) for b in section["bindings"]
    ]
    out = []
    for env in section["envelopes"]:
        m = [0.0] * 12
        for b, w in env:
            for k in range(12):
                m[k] += binding[b][k] * w / WEIGHT_UNIT
        out.append(m)
    return out


def apply(m: list[float], v) -> tuple[float, float, float]:
    return tuple(
        m[4 * i] * v[0] + m[4 * i + 1] * v[1] + m[4 * i + 2] * v[2] + m[4 * i + 3] for i in range(3)
    )

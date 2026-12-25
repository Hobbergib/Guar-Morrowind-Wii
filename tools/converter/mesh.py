"""Converts Morrowind models (NIF) to Guar's Wii model files (.gmd).

A NIF model is a tree of nodes, each with its own transform, with shapes at
the leaves and render settings (texture, alpha, material colors) attached to
nodes and inherited by their children. The Wii shouldn't walk trees, so the
converter flattens each model the way OpenMW's scene optimizer does at load
time:

* Every shape is moved into the model's own space, so nodes disappear.
* Shapes with the same material are merged into one batch: one GX display
  list per material.
* Each batch's triangles are joined into strips where they share edges, so
  the Wii transforms about one vertex per triangle instead of three.

What's left out, following OpenMW's loader (components/nifosg/nifloader.cpp):

* Collision shapes (under a RootCollisionNode). Collision is converted
  separately later.
* Hidden nodes (flag bit 0). OpenMW starts them hidden even when a
  visibility controller (NiVisController) can show them later; those are
  reported separately, since controllers aren't converted yet.
* Shapes named "shadow..." or "tri shadow...", and editor markers ("tri
  editormarker..." in models marked with an "MRK" string).
* All but one child of a switch node (its initial one) and of a level of
  detail node (NiLODNode: the level shown up close, lod_near_children).
* Skinned shapes are kept, with their skeleton and weights (skin.py), for
  the Wii's matrix palette.
* Keyframe animations a model plays by itself (AutoPlay, anim.py) are
  kept: a shape under an animated node becomes a skinned shape with one
  bone, its own node, so the Wii poses it with the skeleton each frame.
  An actor's come from its animation set (animset.py), which moves its nodes
  the same way. Others (an activator's .kf) wait: those nodes
  stand at rest.
* For now: particles and lines; billboards don't turn to face the camera
  yet.

Vertex data uses compact GX formats (see docs/formats.md):

* Positions: 16-bit integers. The model's center and scale go in the header
  and become part of its matrix, so every model uses the full 16-bit range.
* Normals: 8-bit, 64 = 1.0 (the fixed point GX uses for 8-bit normals).
* Colors: RGBA8. Texture coordinates: 16-bit with a per-model fixed point.

Each attribute has its own array and its own index in the display lists, so
each array is deduplicated separately.
"""

from __future__ import annotations

import dataclasses
import math
import struct
from dataclasses import dataclass, field
from typing import Callable

import anim
import animset
import skin
from nif import NifFile, Record

GMD_MAGIC = b"GMDL"
GMD_VERSION = 2
GMD_VERSION_SKINNED = 3  # a model with a skin section (skin.py)
GMD_VERSION_ANIMATED = 5  # a skin section and an animation section (anim.py)
# Version 2 added the collision section's offset and size (collision.py);
# version 3 the skin section's, for skinned models only; version 5 the
# animation section's, and the flags (u32).
GMD_HEADER = struct.Struct(">4sHHHBx5f8IIIIIIII4x")  # 96 bytes
GMD_FLAG_SKIN = 0x01  # version 5: some shapes are skinned in the NIF (not only animated parts)
GMD_HEADER_SIZE = GMD_HEADER.size
GMD_BATCH = struct.Struct(">IIHHBBHBBB4B3B3B3x")  # 32 bytes

# Models use this vertex format slot; draw2d uses 0 and 1.
GX_VTXFMT = 2
GX_TRIANGLES = 0x90
GX_TRIANGLESTRIP = 0x98
GX_NOP = 0x00
MAX_VERTICES_PER_COMMAND = 65535  # a multiple of 3

ATTR_NORMAL = 0x01
ATTR_COLOR = 0x02
ATTR_UV = 0x04
ATTR_MATRIX = 0x08  # each vertex starts with its matrix slot (GX_VA_PTNMTXIDX, a byte)

VERTEX_COLOR_NONE = 0
VERTEX_COLOR_EMISSIVE = 1
VERTEX_COLOR_AMBIENT_DIFFUSE = 2

RENDER_TWO_SIDED = 0x01
RENDER_NO_DEPTH_TEST = 0x02
RENDER_NO_DEPTH_WRITE = 0x04

NO_TEXTURE = 0xFFFF
# GX skips a vertex whose 16-bit position index is 0xFFFF, so arrays hold at
# most 65,535 entries (indices 0 to 0xFFFE).
MAX_ENTRIES = 0xFFFF

# NiTexturingProperty clamp modes: 0 clamp both, 1 clamp S wrap T, 2 wrap S
# clamp T, 3 wrap both.
CLAMP_WRAP_BOTH = 3

IDENTITY = (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)


class MeshError(Exception):
    pass


# --------------------------------------------------------------------------
# Transforms: rotation (row-major 3x3), translation, uniform scale.
# A point p maps to scale * (R p) + t, as in OpenMW's NiTransform.
# --------------------------------------------------------------------------


@dataclass(frozen=True)
class Transform:
    rotation: tuple[float, ...] = IDENTITY
    translation: tuple[float, ...] = (0.0, 0.0, 0.0)
    scale: float = 1.0

    def then(self, child: Transform) -> Transform:
        """This transform applied after child's (child is inside self)."""
        r, c = self.rotation, child.rotation
        rot = tuple(
            sum(r[3 * i + k] * c[3 * k + j] for k in range(3)) for i in range(3) for j in range(3)
        )
        t = self.apply(child.translation)
        return Transform(rot, t, self.scale * child.scale)

    def rotate(self, v) -> tuple[float, float, float]:
        r = self.rotation
        return (
            r[0] * v[0] + r[1] * v[1] + r[2] * v[2],
            r[3] * v[0] + r[4] * v[1] + r[5] * v[2],
            r[6] * v[0] + r[7] * v[1] + r[8] * v[2],
        )

    def apply(self, v) -> tuple[float, float, float]:
        x, y, z = self.rotate(v)
        s, t = self.scale, self.translation
        return (s * x + t[0], s * y + t[1], s * z + t[2])

    def inverse(self) -> Transform:
        """The transform undoing this one (its rotation a rotation)."""
        r = self.rotation
        rt = (r[0], r[3], r[6], r[1], r[4], r[7], r[2], r[5], r[8])
        s = 1.0 / self.scale if self.scale else 1.0
        back = Transform(rt, (0.0, 0.0, 0.0), s).apply(self.translation)
        return Transform(rt, (-back[0], -back[1], -back[2]), s)


def node_transform(rec: Record) -> Transform:
    return Transform(rec.rotation, rec.translation, rec.scale)


# --------------------------------------------------------------------------
# Materials
# --------------------------------------------------------------------------


@dataclass(frozen=True)
class Material:
    texture: str | None  # game path of the base texture as the model names it
    clamp: int = CLAMP_WRAP_BOTH
    alpha_flags: int = 0  # NiAlphaProperty flags (blending, test function)
    alpha_threshold: int = 0
    diffuse: tuple[float, float, float, float] = (1.0, 1.0, 1.0, 1.0)
    ambient: tuple[float, float, float] = (1.0, 1.0, 1.0)
    emissive: tuple[float, float, float] = (0.0, 0.0, 0.0)
    vertex_colors: int = VERTEX_COLOR_NONE
    render_flags: int = 0
    attributes: int = 0


def resolve_material(
    nif: NifFile, props: dict[str, Record], has_colors: bool, notes: list[str]
) -> Material:
    """The material a shape is drawn with, from the properties it inherits.
    Follows applyDrawableProperties in OpenMW's nifloader.cpp."""
    texture, clamp = None, CLAMP_WRAP_BOTH
    tex_prop = props.get("NiTexturingProperty")
    if tex_prop is not None:
        if tex_prop.textures and tex_prop.textures[0] is not None:
            slot = tex_prop.textures[0]
            source = nif.get(slot["source"])
            if source is not None and source.external:
                texture = source.filename
                clamp = slot["clamp"] & 3
            elif source is not None:
                notes.append("texture embedded in the model (not converted yet)")
        if any(t is not None for t in tex_prop.textures[1:]):
            notes.append("extra texture slots (dark, detail, glow, decal) not converted yet")

    diffuse, ambient, emissive = (1.0, 1.0, 1.0, 1.0), (1.0, 1.0, 1.0), (0.0, 0.0, 0.0)
    mat = props.get("NiMaterialProperty")
    if mat is not None:
        diffuse = (*mat.diffuse, mat.alpha)
        ambient = mat.ambient
        emissive = mat.emissive

    vertex_colors = VERTEX_COLOR_AMBIENT_DIFFUSE if has_colors else VERTEX_COLOR_NONE
    vc = props.get("NiVertexColorProperty")
    if vc is not None:
        if vc.vertex_mode == 0:  # source ignore
            vertex_colors = VERTEX_COLOR_NONE
        elif vc.vertex_mode == 1:  # source emissive
            vertex_colors = VERTEX_COLOR_EMISSIVE
        elif vc.lighting_mode == 0:  # source ambient/diffuse, lighting emissive only
            vertex_colors = VERTEX_COLOR_NONE
            diffuse = (0.0, 0.0, 0.0, diffuse[3])
            ambient = (0.0, 0.0, 0.0)
        else:
            vertex_colors = VERTEX_COLOR_AMBIENT_DIFFUSE
    if not has_colors:
        # Told to use vertex colors that aren't there: OpenMW uses white.
        if vertex_colors == VERTEX_COLOR_AMBIENT_DIFFUSE:
            ambient, diffuse = (1.0, 1.0, 1.0), (1.0, 1.0, 1.0, 1.0)
        elif vertex_colors == VERTEX_COLOR_EMISSIVE:
            emissive = (1.0, 1.0, 1.0)
        vertex_colors = VERTEX_COLOR_NONE

    alpha_flags = alpha_threshold = 0
    alpha = props.get("NiAlphaProperty")
    if alpha is not None:
        alpha_flags, alpha_threshold = alpha.flags, alpha.threshold

    render_flags = 0
    zbuf = props.get("NiZBufferProperty")
    if zbuf is not None:
        if not zbuf.flags & 1:
            render_flags |= RENDER_NO_DEPTH_TEST
        if not zbuf.flags & 2:
            render_flags |= RENDER_NO_DEPTH_WRITE
    stencil = props.get("NiStencilProperty")
    if stencil is not None and stencil.draw_mode == 3:  # both sides
        render_flags |= RENDER_TWO_SIDED

    return Material(
        texture,
        clamp,
        alpha_flags,
        alpha_threshold,
        diffuse,
        ambient,
        emissive,
        vertex_colors,
        render_flags,
    )


# --------------------------------------------------------------------------
# Flattening
# --------------------------------------------------------------------------


@dataclass
class ShapeInstance:
    shape: Record
    data: Record
    transform: Transform
    material: Material
    triangles: list[tuple[int, int, int]]
    skin: skin.ShapeSkin | None = None  # skinned: vertices stay in skin space


@dataclass
class FlattenResult:
    shapes: list[ShapeInstance] = field(default_factory=list)
    skipped: dict[str, int] = field(default_factory=dict)  # reason -> shapes
    notes: list[str] = field(default_factory=list)
    bones: skin.SkinBones | None = None  # the skeleton its skinned shapes use
    tracks: dict[int, anim.Track] = field(default_factory=dict)  # bone -> its animation
    actor: animset.AnimSet | None = None  # an actor's: the set that moves its bones
    skinned: bool = False  # a shape is skinned in the NIF (not only by an animation)

    def skip(self, reason: str) -> None:
        self.skipped[reason] = self.skipped.get(reason, 0) + 1


GEOMETRY_TYPES = {"NiTriShape", "NiTriStrips"}
OTHER_DRAWABLES = {
    "NiParticles": "particles",
    "NiAutoNormalParticles": "particles",
    "NiRotatingParticles": "particles",
    "NiLines": "lines",
}


def shape_triangles(data: Record) -> list[tuple[int, int, int]]:
    """Triangles of a shape's data, with strips unrolled and degenerate
    triangles dropped. Winding is kept: counterclockwise is the front."""
    if data.type == "NiTriShapeData":
        t = data.triangles
        tris = [(t[i], t[i + 1], t[i + 2]) for i in range(0, len(t) - 2, 3)]
    else:
        tris = []
        for strip in data.strips:
            for i in range(len(strip) - 2):
                a, b, c = strip[i], strip[i + 1], strip[i + 2]
                tris.append((a, b, c) if i % 2 == 0 else (b, a, c))
    n = data.num_vertices
    out = []
    for a, b, c in tris:
        if a == b or b == c or a == c:
            continue
        if max(a, b, c) >= n:
            raise MeshError(f"triangle uses vertex {max(a, b, c)} of {n}")
        out.append((a, b, c))
    return out


def _has_vis_controller(nif: NifFile, rec: Record) -> bool:
    ctrl = nif.get(getattr(rec, "controller", -1))
    seen = 0
    while ctrl is not None and seen < 64:
        if ctrl.type == "NiVisController":
            return True
        ctrl = nif.get(ctrl.next)
        seen += 1
    return False


def _has_marker_string(nif: NifFile, rec: Record) -> bool:
    extra = nif.get(rec.extra)
    seen = 0
    while extra is not None and seen < 64:
        if extra.type == "NiStringExtraData" and extra.string == "MRK":
            return True
        extra = nif.get(extra.next)
        seen += 1
    return False


def lod_near_children(rec: Record) -> tuple[int, ...]:
    """An NiLODNode's level that OpenMW shows up close, as the only one
    drawn: the last child whose range holds distance 0 (where ranges
    overlap, OpenMW's nifloader keeps the last child's), else the one that
    starts nearest. A child without a range is never shown. Guar draws it
    at every distance (levels switch further out than the Wii sees, mostly:
    the Optimization Patch's trees at 12,000 units); collision keeps every
    level, as OpenMW's does."""
    levels = list(zip(rec.children, getattr(rec, "lod_levels", ())))
    if not levels:
        return ()
    near = [child for child, (lo, hi) in levels if lo <= 0.0 < hi]
    if near:
        return (near[-1],)
    nearest = min(lo for _child, (lo, _hi) in levels)
    return ([child for child, (lo, _hi) in levels if lo == nearest][-1],)


def flatten_model(nif: NifFile, actor: animset.AnimSet | None = None) -> FlattenResult:
    """actor: an actor's animations (animset.build of this file): the nodes
    they move are bones, as those the model moves by itself (AutoPlay) are."""
    result = FlattenResult()
    visited: set[int] = set()
    tracks = own_tracks(nif, actor)
    moved = set(tracks) | set(actor.by_record() if actor is not None else ())

    local_of = local_transform

    def transform_of(rotation, translation, scale) -> Transform:
        return Transform(tuple(rotation), tuple(translation), scale)

    def walk(
        link: int, parent: Transform, props: dict, hidden: str, markers: bool, animated: bool
    ) -> None:
        # hidden: why shapes under this node aren't drawn, or "". animated:
        # an ancestor plays an animation by itself.
        rec = nif.get(link)
        if rec is None or rec.index in visited:
            return
        visited.add(rec.index)
        if not hasattr(rec, "flags") or not hasattr(rec, "translation"):
            return  # not a scene object
        # OpenMW ignores the root node's own transform, except for skeletons.
        if rec.index == 0 and hasattr(rec, "children") and rec.name.lower() != "bip01":
            world = parent
        else:
            world = parent.then(node_transform(rec))
        animated = animated or rec.index in moved
        props = dict(props)
        for prop_link in rec.properties:
            prop = nif.get(prop_link)
            if prop is not None:
                props[prop.type] = prop
        # As OpenMW's loader: a hidden node starts hidden, with or without a
        # visibility controller (which would show it while it animates).
        if rec.type == "RootCollisionNode":
            hidden = hidden or "hidden or collision"
        if rec.flags & 1:
            animated = _has_vis_controller(nif, rec)
            hidden = hidden or (
                "animated visibility (not converted yet)" if animated else "hidden or collision"
            )

        if rec.type in GEOMETRY_TYPES:
            name = rec.name.lower()
            if hidden:
                result.skip(hidden)
            elif name.startswith(("shadow", "tri shadow")):
                result.skip("shadow")
            elif markers and name.startswith("tri editormarker"):
                result.skip("editor marker")
            else:
                data = nif.get(rec.data)
                if data is None or data.type not in ("NiTriShapeData", "NiTriStripsData"):
                    result.skip("no geometry data")
                else:
                    notes: list[str] = []
                    material = resolve_material(nif, props, bool(data.colors), notes)
                    result.notes.extend(notes)
                    tris = shape_triangles(data)
                    shape_skin = None
                    if rec.skin >= 0 and tris and data.vertices:
                        if result.bones is None:
                            result.bones = skin.SkinBones(skin.parent_records(nif))
                        shape_skin = skin.shape_skin(
                            nif, rec, len(data.vertices) // 3, result.bones, local_of, transform_of
                        )
                        if shape_skin is not None:
                            shape_skin.post = _drawn_post(nif, rec, shape_skin.post, result.bones)
                    result.skinned |= shape_skin is not None
                    if shape_skin is None and animated and rec.skin < 0 and tris and data.vertices:
                        # Moved by an animated node: bound to its own node
                        # with all its weight, so the Wii poses it as a bone.
                        if result.bones is None:
                            result.bones = skin.SkinBones(skin.parent_records(nif))
                        try:
                            bone = result.bones.add(nif, rec.index, local_of)
                        except ValueError:
                            bone = None
                        if bone is not None:
                            count = len(data.vertices) // 3
                            shape_skin = skin.ShapeSkin(
                                [bone], [Transform()], Transform(), [[(0, 1.0)]] * count
                            )
                    if rec.skin >= 0 and shape_skin is None:
                        result.skip("skinned, with a skin that doesn't read")
                    elif tris and data.vertices:
                        # A skinned shape keeps its vertices in skin space:
                        # its bones place it (skin.py).
                        placed = Transform() if shape_skin else world
                        result.shapes.append(
                            ShapeInstance(rec, data, placed, material, tris, shape_skin)
                        )
                    else:
                        result.skip("empty")
        elif rec.type in OTHER_DRAWABLES and not hidden:
            result.skip(f"{OTHER_DRAWABLES[rec.type]} (not converted yet)")

        if rec.type == "NiSwitchNode":
            children = rec.children[rec.initial_index : rec.initial_index + 1]
        elif rec.type == "NiLODNode":
            children = lod_near_children(rec)
        else:
            children = getattr(rec, "children", ())
        for child in children:
            walk(child, world, props, hidden, markers, animated)

    for root in nif.roots:
        rec = nif.get(root)
        markers = rec is not None and hasattr(rec, "extra") and _has_marker_string(nif, rec)
        walk(root, Transform(), {}, "", markers, False)
    finish_animation(result, tracks, actor)
    return result


def _drawn_post(nif: NifFile, shape: Record, post: Transform, bones: skin.SkinBones) -> Transform:
    """A skinned shape's overall transform as OpenMW draws its file. The
    skinned result is drawn under the shape's nodes (its own included), and
    RigGeometry::updateSkinToSkelMatrix undoes the nodes below the skeleton
    (the root) down to the skin's root bone when the shape is under it, else
    down to the shape's parent, before the NiSkinData's own transform. So:
    world(shape) * post * inverse(world(last node undone)), the bones' places
    themselves counted from the model's root as here. The game's own files
    leave these at rest; the Morrowind Optimization Patch's armor and
    clothes move the shape and take it back in their NiSkinData."""
    chain = []  # the root first, the shape last
    at = shape.index
    while at is not None and at not in chain:
        chain.append(at)
        at = bones.node_parents.get(at)
    chain.reverse()
    instance = nif.records[shape.skin]
    root = nif.get(instance.root)
    root_name = root.name.lower() if root is not None else None
    undone = len(chain) - 1  # through the shape's parent
    for i in range(1, len(chain) - 1):
        if nif.records[chain[i]].name.lower() == root_name:
            undone = i + 1
            break
    worlds = [Transform()]
    for record in chain:
        worlds.append(worlds[-1].then(local_transform(nif.records[record])))
    return worlds[len(chain)].then(post).then(worlds[undone].inverse())


def local_transform(rec: Record) -> Transform:
    """A node's transform as flatten_model draws it: the root's own is
    ignored, except a skeleton's (OpenMW's loader)."""
    if rec.index == 0 and hasattr(rec, "children") and rec.name.lower() != "bip01":
        return Transform()
    return node_transform(rec)


def own_tracks(nif: NifFile, actor: animset.AnimSet | None) -> dict[int, anim.Track]:
    """The nodes a file moves by itself (AutoPlay), without those an actor's
    animations move instead."""
    tracks = anim.autoplay_tracks(nif)
    for record in actor.by_record() if actor is not None else ():
        tracks.pop(record, None)
    return tracks


def finish_animation(
    result: FlattenResult, tracks: dict[int, anim.Track], actor: animset.AnimSet | None
) -> None:
    """The animated nodes among the result's bones get their tracks, and an
    actor's model its set, if it moves any of them."""
    if result.bones is None or not any(s.skin for s in result.shapes):
        return
    bones = result.bones.by_record
    result.tracks = {
        bone: tracks[record]
        for record, bone in sorted(bones.items(), key=lambda kv: kv[1])
        if record in tracks
    }
    if actor is not None and any(record in bones for record in actor.by_record()):
        result.actor = actor


# --------------------------------------------------------------------------
# Building the GX model
# --------------------------------------------------------------------------


@dataclass
class GxBatch:
    material: Material
    texture_index: int  # into GxModel.textures, or NO_TEXTURE
    attributes: int
    indices: list[tuple[int, ...]]  # per corner: [matrix slot], position, [normal], [color], [uv]
    palette: list[int] = field(default_factory=list)  # skinned: its envelopes, by slot

    @property
    def triangle_count(self) -> int:
        return len(self.indices) // 3


@dataclass
class GxModel:
    center: tuple[float, float, float]
    scale: float  # model units per position step
    radius: float
    uv_frac: int
    positions: list[tuple[int, int, int]]
    normals: list[tuple[int, int, int]]
    colors: list[tuple[int, int, int, int]]
    uvs: list[tuple[int, int]]
    textures: list[str]
    batches: list[GxBatch]
    collision: bytes = b""  # the collision section (collision.py), or none
    skin: object = None  # skin.SkinSection (or, read back, skin.unpack_skin's dict)
    animation: list = field(default_factory=list)  # (bone, anim.Track) each
    set_name: str = ""  # an actor's: its animation set (animset.py)
    set_map: list[int] = field(default_factory=list)  # each bone's in the set, or -1
    skinned: bool = False  # some shapes are skinned in the NIF (GMD_FLAG_SKIN)

    @property
    def triangle_count(self) -> int:
        return sum(b.triangle_count for b in self.batches)


class _Pool:
    """Deduplicating array: each distinct value is stored once."""

    def __init__(self) -> None:
        self.items: list[tuple] = []
        self.index: dict[tuple, int] = {}

    def add(self, value: tuple) -> int:
        i = self.index.get(value)
        if i is None:
            i = self.index[value] = len(self.items)
            self.items.append(value)
        return i


def _clamp_byte(v: float) -> int:
    return max(0, min(255, round(v * 255)))


def _quantize_normal(n) -> tuple[int, int, int]:
    length = math.sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2])
    if not length >= 1e-6:  # NaN too
        return (0, 0, 64)
    return tuple(max(-64, min(64, round(c / length * 64))) for c in n)


# A texture coordinate past this fits 16 bits at no precision at all: only
# broken data has one (two of Project Atlas's doors have -3e38).
UV_LIMIT = 32767.0


def _uv_usable(x: float) -> bool:
    return math.isfinite(x) and abs(x) <= UV_LIMIT


def _face_normal(world, triangles, vertex: int) -> tuple[float, float, float]:
    """The sum of the unit normals of the triangles that use vertex, in
    model space: a normal for a vertex whose own is broken (NaN)."""
    total = [0.0, 0.0, 0.0]
    for tri in triangles:
        if vertex not in tri:
            continue
        a, b, c = (world[i] for i in tri)
        e1 = [b[k] - a[k] for k in range(3)]
        e2 = [c[k] - a[k] for k in range(3)]
        n = (
            e1[1] * e2[2] - e1[2] * e2[1],
            e1[2] * e2[0] - e1[0] * e2[2],
            e1[0] * e2[1] - e1[1] * e2[0],
        )
        length = math.sqrt(sum(x * x for x in n))
        if length > 0:
            for k in range(3):
                total[k] += n[k] / length
    return tuple(total)


def uv_frac_for(max_abs: float) -> int:
    """The most fractional bits that keep every texture coordinate in 16 bits."""
    frac = 14
    while frac > 0 and max_abs * (1 << frac) > 32767:
        frac -= 1
    return frac


def build_model(
    flat: FlattenResult, texture_path: Callable[[str], str] = lambda name: name
) -> GxModel:
    """Merges flattened shapes into one batch per material. texture_path
    maps a texture name from the model to the name stored in the file."""
    if not flat.shapes:
        raise MeshError("nothing to draw")

    # Positions as stored (model space; a skinned shape's, skin space), and
    # the bounds that set the quantization.
    world_positions = []
    for inst in flat.shapes:
        v = inst.data.vertices
        world_positions.append([inst.transform.apply(v[i : i + 3]) for i in range(0, len(v), 3)])

    # Skinned shapes: each vertex's envelope (its bones' bindings and
    # weights, skin.py), and where the rest pose puts it, for the bounds.
    bindings: dict[tuple, int] = {}
    envelopes: dict[tuple, int] = {}
    envelope_matrix: dict[int, list[float]] = {}
    binding_matrix: list[list[float]] = []
    rest_world = [skin.matrix_3x4(t) for t in flat.bones.world()] if flat.bones else []
    shape_envelopes: list[list[int] | None] = []
    drawn_positions = []  # model space, as drawn at rest
    for inst, stored in zip(flat.shapes, world_positions):
        sk = inst.skin
        if sk is None:
            shape_envelopes.append(None)
            drawn_positions.append(stored)
            continue
        ids = []
        for k, bone in enumerate(sk.bones):
            key = (bone, sk.to_bone[k], sk.post)
            if key not in bindings:
                bindings[key] = len(bindings)
                binding_matrix.append(
                    skin.mat_mul(
                        skin.matrix_3x4(sk.post),
                        skin.mat_mul(rest_world[bone], skin.matrix_3x4(sk.to_bone[k])),
                    )
                )
            ids.append(bindings[key])
        per_vertex, posed = [], []
        for i, p in enumerate(stored):
            env = tuple(sorted((ids[k], steps) for k, steps in skin.quantize(sk.influences[i])))
            if env not in envelopes:
                envelopes[env] = len(envelopes)
                m = [0.0] * 12
                for b, steps in env:
                    for j in range(12):
                        m[j] += binding_matrix[b][j] * steps / skin.WEIGHT_STEPS
                envelope_matrix[envelopes[env]] = m
            per_vertex.append(envelopes[env])
            posed.append(skin.apply(envelope_matrix[envelopes[env]], p))
        shape_envelopes.append(per_vertex)
        drawn_positions.append(posed)
    # The center: the stored positions' (it quantizes them), or for an
    # animated model, where the rest pose draws them, so the bounding sphere
    # sits on the model: a part bound to its own node is stored in that
    # node's space, maybe far from where it's drawn. Positions are stored
    # relative to the center either way.
    animated = flat.tracks or flat.actor is not None
    placed = drawn_positions if animated else world_positions
    lo = [min(p[k] for ps in placed for p in ps) for k in range(3)]
    hi = [max(p[k] for ps in placed for p in ps) for k in range(3)]
    center = tuple((lo[k] + hi[k]) / 2 for k in range(3))
    extent = max(abs(p[k] - center[k]) for ps in world_positions for p in ps for k in range(3))
    scale = extent / 32767 if extent > 0 else 1.0
    radius = max(math.dist(p, center) for ps in drawn_positions for p in ps)
    if animated and envelopes:
        boxes: dict[int, list[list[float]]] = {}  # envelope -> its vertices' box, stored
        for per_vertex, stored in zip(shape_envelopes, world_positions):
            for e, p in zip(per_vertex or (), stored):
                box = boxes.setdefault(e, [list(p), list(p)])
                for k in range(3):
                    box[0][k] = min(box[0][k], p[k])
                    box[1][k] = max(box[1][k], p[k])
        order = [key for key, _ in sorted(bindings.items(), key=lambda kv: kv[1])]
        envs = [env for env, _ in sorted(envelopes.items(), key=lambda kv: kv[1])]
        rest = radius
        if flat.tracks:
            radius = max(radius, _animated_radius(flat, order, envs, boxes, center))
        if flat.actor is not None:  # its own parts swing (radius - rest) wherever it goes
            records = {bone: record for record, bone in flat.bones.by_record.items()}
            bound = [(records[bone], to_bone, post) for bone, to_bone, post in order]
            moves = [(b, boxes[e]) for e, env in enumerate(envs) if e in boxes for b, _w in env]
            radius = max(radius, animset.reach(flat.actor, bound, moves, center) + radius - rest)
        radius += scale  # positions are stored to the step: the Wii's are that close

    max_uv = 0.0
    for inst in flat.shapes:
        if inst.data.uv_sets:
            usable = [abs(x) for x in inst.data.uv_sets[0] if _uv_usable(x)]
            max_uv = max(max_uv, max(usable, default=0.0))
            if len(usable) < len(inst.data.uv_sets[0]):
                flat.notes.append("texture coordinates past 16 bits (broken data) clamped")
    uv_frac = uv_frac_for(max_uv)
    uv_one = 1 << uv_frac
    uv_max = 32767 / uv_one

    def uv_step(x: float) -> int:
        x = max(-uv_max, min(uv_max, x)) if math.isfinite(x) else 0.0
        return round(x * uv_one)

    positions, normals, colors, uvs = _Pool(), _Pool(), _Pool(), _Pool()
    textures: list[str] = []
    batches: dict[Material, GxBatch] = {}

    for inst, world, vertex_envelopes in zip(flat.shapes, world_positions, shape_envelopes):
        data = inst.data
        mat = inst.material
        attrs = ATTR_MATRIX if vertex_envelopes is not None else 0
        if data.normals:
            attrs |= ATTR_NORMAL
        if data.colors and mat.vertex_colors != VERTEX_COLOR_NONE:
            attrs |= ATTR_COLOR
        if data.uv_sets and mat.texture is not None:
            attrs |= ATTR_UV
        key = dataclasses.replace(mat, attributes=attrs)
        batch = batches.get(key)
        if batch is None:
            tex_index = NO_TEXTURE
            if mat.texture is not None:
                path = texture_path(mat.texture)
                if path not in textures:
                    textures.append(path)
                tex_index = textures.index(path)
            batch = batches[key] = GxBatch(key, tex_index, attrs, [])

        vertex_ids = []
        for i, p in enumerate(world):
            ids = [positions.add(tuple(round((p[k] - center[k]) / scale) for k in range(3)))]
            if attrs & ATTR_NORMAL:
                n = data.normals[3 * i : 3 * i + 3]
                if all(math.isfinite(x) for x in n):
                    n = inst.transform.rotate(n)
                else:
                    n = _face_normal(world, inst.triangles, i)
                    flat.notes.append("broken normals (NaN) made from their triangles")
                ids.append(normals.add(_quantize_normal(n)))
            if attrs & ATTR_COLOR:
                c = data.colors[4 * i : 4 * i + 4]
                ids.append(colors.add(tuple(_clamp_byte(x) for x in c)))
            if attrs & ATTR_UV:
                u, v = data.uv_sets[0][2 * i : 2 * i + 2]
                ids.append(uvs.add((uv_step(u), uv_step(v))))
            if vertex_envelopes is not None:
                ids.insert(0, vertex_envelopes[i])  # its envelope, a slot once grouped
            vertex_ids.append(tuple(ids))
        for a, b, c in inst.triangles:
            batch.indices.extend((vertex_ids[a], vertex_ids[b], vertex_ids[c]))

    for name, pool in (("positions", positions), ("normals", normals), ("colors", colors)):
        if len(pool.items) > MAX_ENTRIES:
            raise MeshError(f"too many {name} for 16-bit indices: {len(pool.items)}")
    if len(uvs.items) > MAX_ENTRIES:
        raise MeshError(f"too many texture coordinates for 16-bit indices: {len(uvs.items)}")
    if len(textures) >= NO_TEXTURE:
        raise MeshError("too many textures")

    # A skinned batch splits into groups of triangles needing at most ten
    # envelopes, each loaded into a matrix slot (skin.group_triangles).
    split: list[GxBatch] = []
    for batch in batches.values():
        if not batch.attributes & ATTR_MATRIX:
            split.append(batch)
            continue
        tris = [batch.indices[i : i + 3] for i in range(0, len(batch.indices), 3)]
        for group in skin.group_triangles([tuple(c[0] for c in t) for t in tris]):
            palette = sorted({c[0] for t in group for c in tris[t]})
            slot = {e: 3 * k for k, e in enumerate(palette)}  # GX_PNMTX0 + 3k
            indices = [(slot[c[0]],) + tuple(c[1:]) for t in group for c in tris[t]]
            split.append(
                GxBatch(batch.material, batch.texture_index, batch.attributes, indices, palette)
            )

    # Opaque batches first, then alpha-tested, then blended, so the engine
    # can draw them in file order.
    def order(batch: GxBatch) -> int:
        flags = batch.material.alpha_flags
        return 2 if flags & 1 else 1 if flags & 0x200 else 0

    skin_section = None
    if bindings:
        for what, count, limit in (
            ("bones", len(flat.bones.names), skin.MAX_BONES),
            ("bone bindings", len(bindings), skin.MAX_BINDINGS),
            ("bone and weight mixes", len(envelopes), skin.MAX_ENVELOPES),
        ):
            if count > limit:
                raise MeshError(
                    f"too many {what} for the Wii's skinning: {count} (at most {limit})"
                )
        skin_section = skin.SkinSection(
            bones=flat.bones,
            bindings=[key for key, _ in sorted(bindings.items(), key=lambda kv: kv[1])],
            envelopes=[env for env, _ in sorted(envelopes.items(), key=lambda kv: kv[1])],
            palettes=[],  # write_gmd takes them from the batches, in file order
        )
    animation = sorted(flat.tracks.items()) if skin_section is not None else []
    if len(animation) > anim.MAX_TRACKS:
        raise MeshError(f"too many animated nodes: {len(animation)} (at most {anim.MAX_TRACKS})")

    return GxModel(
        center=center,
        scale=scale,
        radius=radius,
        uv_frac=uv_frac,
        positions=positions.items,
        normals=normals.items,
        colors=colors.items,
        uvs=uvs.items,
        textures=textures,
        batches=sorted(split, key=order),
        skin=skin_section,
        animation=animation,
        set_name=flat.actor.name if flat.actor is not None and skin_section else "",
        set_map=_set_map(flat) if flat.actor is not None and skin_section else [],
        skinned=flat.skinned,
    )


def _set_map(flat: FlattenResult) -> list[int]:
    """Which of its animation set's bones each of the model's is, or -1."""
    of_set = flat.actor.by_record()
    out = [-1] * len(flat.bones.names)
    for record, bone in flat.bones.by_record.items():
        out[bone] = of_set.get(record, -1)
    return out


ANIMATION_SAMPLES = 64  # poses the longest cycle is sampled at, for the bounds
ANIMATION_SAMPLED_SECONDS = 120.0  # the most of a cycle sampled
TRACK_SAMPLES = 16  # poses each track's own cycle is sampled at, besides its keys


def _track_clocks(t: anim.Track) -> list[float]:
    """Clocks at which this track is at each of its keys, and at even steps
    through its own cycle, within its first cycle from clock 0: a fast
    track's extremes, which the longest track's samples would step over."""
    if not t.frequency:
        return []
    period = t.period()
    times = [key[0] for ch in (t.rotation, t.translation, t.scale) if ch for key in ch.keys]
    times += [t.start + (t.stop - t.start) * i / TRACK_SAMPLES for i in range(TRACK_SAMPLES + 1)]
    out = []
    for time in times:
        clock = (time - t.phase) / t.frequency
        if period > 0 and t.mode != anim.MODE_CONSTANT:
            clock %= period  # the same pose in the first cycle
        out.append(max(clock, 0.0))
    return out


def _animated_radius(flat, bindings, envelopes, boxes, center) -> float:
    """How far from center the animated model reaches, over its cycle:
    each envelope's box of vertices moved by its matrix at sampled clocks
    (every pose's corners hold the vertices: an upper bound), so culling by
    the bounds never hides a part that's swung out."""
    tracks = flat.tracks
    longest = min(max(t.period() for t in tracks.values()), ANIMATION_SAMPLED_SECONDS)
    clocks = [longest * i / ANIMATION_SAMPLES for i in range(ANIMATION_SAMPLES + 1)]
    for t in tracks.values():  # each track's keys and cycle (a constant one's ends)
        clocks += _track_clocks(t)
    clocks = sorted(set(clocks))
    rest_local = [skin.matrix_3x4(t) for t in flat.bones.local]
    reach = 0.0
    for clock in clocks:
        locals_ = [
            anim.local_matrix(tracks[i], clock) if i in tracks else rest_local[i]
            for i in range(len(flat.bones.parents))
        ]
        world: list[list[float]] = []
        for i, parent in enumerate(flat.bones.parents):
            local = locals_[i]
            world.append(skin.mat_mul(world[parent], local) if parent >= 0 else local)
        binding = [
            skin.mat_mul(skin.matrix_3x4(post), skin.mat_mul(world[bone], skin.matrix_3x4(to_bone)))
            for bone, to_bone, post in bindings
        ]
        for e, env in enumerate(envelopes):
            box = boxes.get(e)
            if box is None:
                continue
            m = [0.0] * 12
            for b, steps in env:
                for j in range(12):
                    m[j] += binding[b][j] * steps / skin.WEIGHT_STEPS
            (x0, y0, z0), (x1, y1, z1) = box
            for corner in ((x, y, z) for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)):
                reach = max(reach, math.dist(skin.apply(m, corner), center))
    return reach


def node_position(nif: NifFile, name: str) -> tuple[float, float, float] | None:
    """Where the node with this name (any case) sits in model space, with
    the same root rule as flatten_model; None if there isn't one. Lights
    hang at a model's "AttachLight" node (OpenMW's SceneUtil::addLight)."""
    wanted = name.lower()
    visited: set[int] = set()

    def walk(link: int, parent: Transform):
        rec = nif.get(link)
        if rec is None or rec.index in visited or not hasattr(rec, "translation"):
            return None
        visited.add(rec.index)
        if rec.index == 0 and hasattr(rec, "children") and rec.name.lower() != "bip01":
            world = parent
        else:
            world = parent.then(node_transform(rec))
        if rec.name.lower() == wanted:
            return world.translation
        for child in getattr(rec, "children", ()):
            found = walk(child, world)
            if found is not None:
                return found
        return None

    for root in nif.roots:
        found = walk(root, Transform())
        if found is not None:
            return found
    return None


# --------------------------------------------------------------------------
# Writing and reading .gmd files (docs/formats.md)
# --------------------------------------------------------------------------


def _pad32(data: bytearray, fill: int = 0) -> None:
    data.extend(bytes([fill]) * (-len(data) % 32))


def triangle_strips(triangles: list[tuple]) -> tuple[list[list], list[tuple]]:
    """Joins triangles that share edges into strips.

    triangles: (a, b, c) of any hashable vertices, counterclockwise. Returns
    the strips (vertex lists, at least two triangles each) and the
    triangles left over. Strips follow GX's order (as OpenGL's): triangle k
    is s[k], s[k+1], s[k+2], with every odd one's winding flipped, so all
    keep the original front face.

    Greedy, like the classic SGI stripper: start from the triangle with the
    fewest neighbors, try its three rotations, keep the longest strip. GX
    transforms every vertex it's sent (it has no cache of transformed
    vertices), so a strip of n triangles costs n + 2 vertices instead of
    3n."""
    # Directed edge (u, v) -> triangles with that edge, and their third vertex.
    edges: dict[tuple, list[tuple[int, object]]] = {}
    for t, (a, b, c) in enumerate(triangles):
        for u, v, w in ((a, b, c), (b, c, a), (c, a, b)):
            edges.setdefault((u, v), []).append((t, w))

    used = bytearray(len(triangles))

    def neighbors(t: int) -> int:
        a, b, c = triangles[t]
        return sum(len(edges.get(e, ())) for e in ((b, a), (c, b), (a, c)))

    def grow(first: tuple, start: int) -> tuple[list, list[int]]:
        strip, taken, seen = list(first), [start], {start}
        while len(strip) < MAX_VERTICES_PER_COMMAND:
            p, q = strip[-2], strip[-1]
            # The next triangle is (p, q, w), or (q, p, w) at an odd position.
            edge = (p, q) if len(strip) % 2 == 0 else (q, p)
            for t, w in edges.get(edge, ()):
                if not used[t] and t not in seen:
                    strip.append(w)
                    taken.append(t)
                    seen.add(t)
                    break
            else:
                break
        return strip, taken

    strips, singles = [], []
    for start in sorted(range(len(triangles)), key=neighbors):
        if used[start]:
            continue
        a, b, c = triangles[start]
        strip, taken = max(
            (grow(rotation, start) for rotation in ((a, b, c), (b, c, a), (c, a, b))),
            key=lambda found: len(found[0]),
        )
        for t in taken:
            used[t] = 1
        if len(taken) > 1:
            strips.append(strip)
        else:
            singles.append(triangles[start])
    return strips, singles


def _vertex_format(attributes: int) -> str:
    """A vertex in a display list: [the matrix slot, a byte], then 16-bit
    indices for position and the batch's other attributes."""
    shorts = 1 + bin(attributes & (ATTR_NORMAL | ATTR_COLOR | ATTR_UV)).count("1")
    return ">" + ("B" if attributes & ATTR_MATRIX else "") + "H" * shorts


def display_list(batch: GxBatch) -> bytes:
    """GX_TRIANGLESTRIP commands for the batch's strips, then GX_TRIANGLES
    for the triangles left over, with 16-bit indices, padded with GX_NOP."""
    out = bytearray()
    per_vertex = struct.Struct(_vertex_format(batch.attributes))
    triangles = [tuple(batch.indices[i : i + 3]) for i in range(0, len(batch.indices), 3)]
    strips, singles = triangle_strips(triangles)
    commands = [(GX_TRIANGLESTRIP, strip) for strip in strips]
    corners = [v for triangle in singles for v in triangle]
    for start in range(0, len(corners), MAX_VERTICES_PER_COMMAND):
        commands.append((GX_TRIANGLES, corners[start : start + MAX_VERTICES_PER_COMMAND]))
    for op, vertices in commands:
        out += struct.pack(">BH", op | GX_VTXFMT, len(vertices))
        for ids in vertices:
            out += per_vertex.pack(*ids)
    _pad32(out, GX_NOP)
    return bytes(out)


def write_gmd(model: GxModel) -> bytes:
    out = bytearray(GMD_HEADER_SIZE)
    batch_table = len(out)
    out += bytes(GMD_BATCH.size * len(model.batches))
    _pad32(out)

    for name in model.textures:
        encoded = name.encode("latin-1")
        if len(encoded) > 255:
            raise MeshError(f"texture name too long: {name}")
        out += bytes([len(encoded)]) + encoded
    _pad32(out)

    arrays = []
    for items, fmt in (
        (model.positions, ">3h"),
        (model.normals, ">3b"),
        (model.colors, ">4B"),
        (model.uvs, ">2h"),
    ):
        offset = len(out)
        packer = struct.Struct(fmt)
        for item in items:
            out += packer.pack(*item)
        _pad32(out)
        arrays += [offset if items else 0, len(items)]

    batch_entries = []
    for batch in model.batches:
        offset = len(out)
        dl = display_list(batch)
        out += dl
        m = batch.material
        batch_entries.append(
            GMD_BATCH.pack(
                offset,
                len(dl),
                batch.texture_index,
                min(batch.triangle_count, 0xFFFF),
                batch.attributes,
                m.vertex_colors,
                m.alpha_flags,
                m.alpha_threshold,
                m.render_flags,
                m.clamp,
                *(_clamp_byte(c) for c in m.diffuse),
                *(_clamp_byte(c) for c in m.ambient),
                *(_clamp_byte(c) for c in m.emissive),
            )
        )
    out[batch_table : batch_table + len(b"".join(batch_entries))] = b"".join(batch_entries)

    _pad32(out)
    collision_at = len(out) if model.collision else 0
    out += model.collision

    skin_section = b""
    if model.skin is not None:
        model.skin.palettes = [b.palette for b in model.batches]
        _pad32(out)
        skin_section = skin.pack_skin(model.skin)
    skin_at = len(out) if skin_section else 0
    out += skin_section

    anim_section = b""
    if skin_section and (model.animation or model.set_name):
        anim_section = anim.pack_anim(model.animation, model.set_name, model.set_map)
    if anim_section:
        _pad32(out)
    anim_at = len(out) if anim_section else 0
    out += anim_section

    if anim_section:
        version = GMD_VERSION_ANIMATED
    else:
        version = GMD_VERSION_SKINNED if skin_section else GMD_VERSION
    out[: GMD_HEADER.size] = GMD_HEADER.pack(
        GMD_MAGIC,
        version,
        len(model.batches),
        len(model.textures),
        model.uv_frac,
        model.scale,
        *model.center,
        model.radius,
        *arrays,
        collision_at,
        len(model.collision),
        skin_at,
        len(skin_section),
        anim_at,
        len(anim_section),
        GMD_FLAG_SKIN if model.skinned and anim_section else 0,
    )
    return bytes(out)


def gmd_summary(data: bytes, name: str = "<gmd>") -> tuple[int, int, list[str]]:
    """A .gmd file's batch count, triangle count, and texture names, read
    from its header and tables only (quick, for reports)."""
    if len(data) < GMD_HEADER_SIZE or data[:4] != GMD_MAGIC:
        raise MeshError(f"{name}: not a .gmd file")
    fields = GMD_HEADER.unpack_from(data)
    num_batches, num_textures = fields[2], fields[3]
    triangles = 0
    for b in range(num_batches):
        triangles += GMD_BATCH.unpack_from(data, GMD_HEADER_SIZE + GMD_BATCH.size * b)[3]
    pos = GMD_HEADER_SIZE + GMD_BATCH.size * num_batches
    pos += -pos % 32
    textures = []
    for _ in range(num_textures):
        n = data[pos]
        textures.append(data[pos + 1 : pos + 1 + n].decode("latin-1"))
        pos += 1 + n
    return num_batches, triangles, textures


def gmd_vertices_sent(data: bytes, name: str = "<gmd>") -> int:
    """How many vertices a .gmd file's display lists send to GX."""
    fields = GMD_HEADER.unpack_from(data)
    total = 0
    for b in range(fields[2]):
        f = GMD_BATCH.unpack_from(data, GMD_HEADER_SIZE + GMD_BATCH.size * b)
        dl_offset, dl_size, attrs = f[0], f[1], f[4]
        vertex_size = struct.calcsize(_vertex_format(attrs))
        p, end = dl_offset, dl_offset + dl_size
        while p < end:
            if data[p] == GX_NOP:
                p += 1
                continue
            (count,) = struct.unpack_from(">H", data, p + 1)
            total += count
            p += 3 + count * vertex_size
    return total


ALPHA_BLEND = 0x0001  # NiAlphaProperty flags
ALPHA_TEST = 0x0200
ALPHA_TEST_SHIFT = 10
TEST_GEQUAL = 6
CUTOUT_TEST_THRESHOLD = 128  # texture.CUTOUT_THRESHOLD: what a 1-bit cut-out keeps


def gmd_texture_names(data: bytes) -> list[str]:
    """The texture names a .gmd file lists, in index order."""
    num_batches, num_textures = GMD_HEADER.unpack_from(data)[2:4]
    pos = GMD_HEADER_SIZE + GMD_BATCH.size * num_batches
    pos += -pos % 32
    names = []
    for _ in range(num_textures):
        n = data[pos]
        names.append(data[pos + 1 : pos + 1 + n].decode("latin-1"))
        pos += 1 + n
    return names


def rename_gmd_texture(data: bytes, old: str, new: str) -> bytes:
    """The .gmd with one texture name changed to another of the same length
    (so nothing after it moves)."""
    if len(old) != len(new):
        raise MeshError(f"{new}: not as long as {old}")
    num_batches, num_textures = GMD_HEADER.unpack_from(data)[2:4]
    pos = GMD_HEADER_SIZE + GMD_BATCH.size * num_batches
    pos += -pos % 32
    out = bytearray(data)

    def same(a: str, b: str) -> bool:
        return a.replace("\\", "/").lower() == b.replace("\\", "/").lower()

    for _ in range(num_textures):
        n = data[pos]
        if same(data[pos + 1 : pos + 1 + n].decode("latin-1"), old):
            out[pos + 1 : pos + 1 + n] = new.encode("latin-1")
            return bytes(out)
        pos += 1 + n
    raise MeshError(f"the model has no texture {old}")


def test_blended_cutouts(data: bytes, is_cutout) -> tuple[bytes, int]:
    """Gives blended batches whose texture became a 1-bit cut-out (CMPR) an
    alpha test (alpha >= 128) and depth writes, so the Wii draws them with
    the solid ones: their texels are solid or clear, so blending adds
    nothing, and unsorted blending without depth writes let farther leaves
    and sails show through nearer ones. is_cutout(texture name) -> bool.
    Returns the new bytes and how many batches changed."""
    out = bytearray(data)
    textures = gmd_texture_names(data)
    changed = 0
    for b in range(GMD_HEADER.unpack_from(data)[2]):
        at = GMD_HEADER_SIZE + GMD_BATCH.size * b
        f = list(GMD_BATCH.unpack_from(out, at))
        tex, aflags, rflags = f[2], f[6], f[8]
        if not aflags & ALPHA_BLEND or aflags & ALPHA_TEST or tex == NO_TEXTURE:
            continue
        if not is_cutout(textures[tex]):
            continue
        f[6] = (aflags & ~(7 << ALPHA_TEST_SHIFT)) | ALPHA_TEST | (TEST_GEQUAL << ALPHA_TEST_SHIFT)
        f[7] = CUTOUT_TEST_THRESHOLD
        f[8] = rflags & ~RENDER_NO_DEPTH_WRITE
        GMD_BATCH.pack_into(out, at, *f)
        changed += 1
    return bytes(out), changed


def read_gmd(data: bytes, name: str = "<gmd>") -> GxModel:
    """Reads a .gmd file back, decoding the display lists (for previews and
    tests)."""
    if len(data) < GMD_HEADER_SIZE or data[:4] != GMD_MAGIC:
        raise MeshError(f"{name}: not a .gmd file")
    fields = GMD_HEADER.unpack_from(data)
    _, version, num_batches, num_textures, uv_frac = fields[:5]
    if version not in (GMD_VERSION, GMD_VERSION_SKINNED, GMD_VERSION_ANIMATED):
        raise MeshError(f"{name}: unsupported .gmd version {version}")
    scale, cx, cy, cz, radius = fields[5:10]
    arrays = fields[10:18]
    collision_at, collision_size = fields[18:20]
    skin_at, skin_size = fields[20:22]
    anim_at, anim_size, flags = fields[22:25]
    skin_data = None
    if skin_size:
        try:
            if skin_at + skin_size > len(data):
                raise ValueError("it runs past the end of the file")
            skin_data = skin.unpack_skin(data[skin_at : skin_at + skin_size])
            if len(skin_data["palettes"]) != num_batches:
                raise ValueError("its palettes don't match the batches")
        except (struct.error, ValueError) as e:
            raise MeshError(f"{name}: damaged skin section ({e})") from None
    animation, set_name, set_map = [], "", []
    if anim_size:
        try:
            if anim_at + anim_size > len(data) or skin_data is None:
                raise ValueError("it runs past the end of the file, or there's no skeleton")
            animation = anim.unpack_anim(data[anim_at : anim_at + anim_size])
            if any(bone >= len(skin_data["bones"]) for bone, _track in animation):
                raise ValueError("a track's bone isn't listed")
            used = anim.unpack_set_ref(data[anim_at : anim_at + anim_size], len(skin_data["bones"]))
            set_name, set_map = used if used is not None else ("", [])
        except (struct.error, ValueError) as e:
            raise MeshError(f"{name}: damaged animation section ({e})") from None

    pos = GMD_HEADER_SIZE + GMD_BATCH.size * num_batches
    pos += -pos % 32
    textures = []
    for _ in range(num_textures):
        n = data[pos]
        textures.append(data[pos + 1 : pos + 1 + n].decode("latin-1"))
        pos += 1 + n

    def array(i: int, fmt: str) -> list[tuple]:
        offset, count = arrays[2 * i], arrays[2 * i + 1]
        packer = struct.Struct(fmt)
        return [packer.unpack_from(data, offset + k * packer.size) for k in range(count)]

    model = GxModel(
        center=(cx, cy, cz),
        scale=scale,
        radius=radius,
        uv_frac=uv_frac,
        positions=array(0, ">3h"),
        normals=array(1, ">3b"),
        colors=array(2, ">4B"),
        uvs=array(3, ">2h"),
        textures=textures,
        batches=[],
        collision=data[collision_at : collision_at + collision_size] if collision_size else b"",
        skin=skin_data,
        animation=animation,
        set_name=set_name,
        set_map=set_map,
        skinned=version == GMD_VERSION_SKINNED or bool(flags & GMD_FLAG_SKIN),
    )
    for b in range(num_batches):
        f = GMD_BATCH.unpack_from(data, GMD_HEADER_SIZE + GMD_BATCH.size * b)
        dl_offset, dl_size, tex, _tris, attrs, vc, aflags, athresh, rflags, clamp = f[:10]
        rgba = f[10:14]
        material = Material(
            textures[tex] if tex != NO_TEXTURE else None,
            clamp,
            aflags,
            athresh,
            tuple(c / 255 for c in rgba),
            tuple(c / 255 for c in f[14:17]),
            tuple(c / 255 for c in f[17:20]),
            vc,
            rflags,
            attrs,
        )
        vertex = struct.Struct(_vertex_format(attrs))
        indices = []
        p, end = dl_offset, dl_offset + dl_size
        while p < end:
            op = data[p]
            if op == GX_NOP:
                p += 1
                continue
            if op not in (GX_TRIANGLES | GX_VTXFMT, GX_TRIANGLESTRIP | GX_VTXFMT):
                raise MeshError(f"{name}: unexpected display list command {op:#04x}")
            (count,) = struct.unpack_from(">H", data, p + 1)
            p += 3
            vertices = []
            for _ in range(count):
                vertices.append(vertex.unpack_from(data, p))
                p += vertex.size
            if op == GX_TRIANGLES | GX_VTXFMT:
                indices.extend(vertices)
                continue
            for k in range(count - 2):
                a, b, c = vertices[k : k + 3]
                indices.extend((a, b, c) if k % 2 == 0 else (b, a, c))
        palette = list(skin_data["palettes"][len(model.batches)]) if skin_data else []
        model.batches.append(GxBatch(material, tex, attrs, indices, palette))
    return model

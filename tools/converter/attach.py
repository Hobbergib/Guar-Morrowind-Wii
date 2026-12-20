"""An NPC's model: body parts hung on its skeleton, as OpenMW attaches them
(components/sceneutil/attach.cpp), flattened into one model (npcs.py says
which parts).

The skeleton is drawn without shapes of its own (NpcAnimation's base-only
instance). A part whose file is skinned (OpenMW loads it as a Skeleton)
gives the skinned shapes whose names start with the part's filter, or with
"tri " and the filter (CopyRigVisitor), bound to the actor's skeleton by
its bones' names: the skeleton's nodes move them, at the part file's own
skin-to-bone transforms. Any other part hangs under the node the part
attaches to, moved by its file's "BoneOffset" node's translation, and
mirrored side to side when that node's name holds "Left" (its triangles
then face the other way, as OpenMW's clockwise front face draws them).
Here such a part is a one-bone skin of that node, so the animation moves it.
"""

from __future__ import annotations

from dataclasses import dataclass

import anim
import skin
from mesh import (
    FlattenResult,
    ShapeInstance,
    Transform,
    finish_animation,
    flatten_model,
    local_transform,
    node_transform,
)
from nif import NifFile

MIRROR_X = (-1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)


@dataclass
class PartFile:
    """A part's file, as attach needs it: read and flattened once, for
    every NPC that wears it."""

    nif: NifFile
    flat: FlattenResult
    skeleton: bool  # skinned: OpenMW loads it as a Skeleton
    offset: tuple[float, float, float]  # its BoneOffset node's translation
    parents: dict[int, int]  # each node record's parent record


def part_file(nif: NifFile) -> PartFile:
    flat = flatten_model(nif)
    skeleton = any(
        getattr(rec, "skin", -1) >= 0
        for rec in nif.records
        if rec.type in ("NiTriShape", "NiTriStrips")
    )
    offset = (0.0, 0.0, 0.0)
    for rec in nif.records:
        if hasattr(rec, "translation") and getattr(rec, "name", "").lower() == "boneoffset":
            offset = tuple(rec.translation)
            break
    return PartFile(nif, flat, skeleton, offset, skin.parent_records(nif))


def node_names(nif: NifFile) -> dict[str, int]:
    """Lowercase node name -> record, the first a walk from the roots meets
    (OpenMW's NodeMapVisitor keeps the first)."""
    out: dict[str, int] = {}
    seen: set[int] = set()

    def walk(link: int) -> None:
        rec = nif.get(link)
        if rec is None or rec.index in seen or not hasattr(rec, "translation"):
            return
        seen.add(rec.index)
        out.setdefault(rec.name.lower(), rec.index)
        for child in getattr(rec, "children", ()) or ():
            walk(child)

    for root in nif.roots:
        walk(root)
    return out


def filter_matches(name: str, wanted: str) -> bool:
    """CopyRigVisitor::filterMatches"""
    name, wanted = name.lower(), wanted.lower()
    return name.startswith(wanted) or (name.startswith("tri ") and name[4:].startswith(wanted))


def dress(
    skeleton: NifFile,
    actor: tuple[dict[int, anim.Track], anim.Group] | None,
    parts: list[tuple[PartFile, str, str]],
) -> FlattenResult:
    """The skeleton wearing parts: (part file, node it hangs on, filter)."""
    result = FlattenResult()
    result.bones = skin.SkinBones(skin.parent_records(skeleton))
    tracks = anim.autoplay_tracks(skeleton)
    if actor is not None:
        tracks.update(actor[0])
    names = node_names(skeleton)

    def bone(record: int) -> int | None:
        try:
            return result.bones.add(skeleton, record, local_transform)
        except ValueError:
            return None

    for part, node, wanted in parts:
        record = names.get(node.lower())
        if record is None:
            result.skip("part with no node to hang on")
            continue
        flat = part.flat
        result.notes.extend(flat.notes)
        for reason, count in flat.skipped.items():
            result.skipped[reason] = result.skipped.get(reason, 0) + count
        if part.skeleton:
            for inst in flat.shapes:
                if inst.shape.skin < 0 or inst.skin is None:
                    continue  # only skinned shapes are copied
                if not filter_matches(inst.shape.name, wanted):
                    continue
                shape_skin = _rebind(inst.skin, flat.bones, names, bone)
                if shape_skin is None:
                    result.skip("skinned part with no bone of the skeleton's")
                    continue
                shape_skin.post = _copied_post(part, inst.shape, wanted)
                result.shapes.append(
                    ShapeInstance(
                        inst.shape,
                        inst.data,
                        Transform(),
                        inst.material,
                        inst.triangles,
                        shape_skin,
                    )
                )
            continue
        at = bone(record)
        if at is None:
            continue
        mirrored = "Left" in skeleton.records[record].name
        hang = Transform(MIRROR_X if mirrored else Transform().rotation, part.offset)
        part_world = flat.bones.world() if flat.bones is not None else []
        for inst in flat.shapes:
            placed = inst.transform
            if inst.skin is not None:
                if inst.shape.skin >= 0:
                    continue  # skinned shapes of a file that isn't (can't be)
                placed = part_world[inst.skin.bones[0]]  # a part's own animation: at rest
            count = len(inst.data.vertices) // 3
            triangles = [(a, c, b) for a, b, c in inst.triangles] if mirrored else inst.triangles
            result.shapes.append(
                ShapeInstance(
                    inst.shape,
                    inst.data,
                    Transform(),
                    inst.material,
                    triangles,
                    skin.ShapeSkin([at], [hang.then(placed)], Transform(), [[(0, 1.0)]] * count),
                )
            )
    result.skinned = any(s.skin for s in result.shapes)
    finish_animation(result, tracks, actor)
    return result


def _copied_post(part: PartFile, shape, wanted: str) -> Transform:
    """A skinned shape's overall transform as OpenMW draws it once attached.
    CopyRigVisitor copies the shape's node together with its ancestors whose
    names also match the filter, under the skeleton, and draws the skin's
    result through their transforms (A, then the shape's own); RigGeometry's
    updateSkinToSkelMatrix undoes the ancestors' (not the shape's) before
    the skin's own transform. So: A * shape * post * inverse(A). The game's
    files leave these at rest; the Morrowind Optimization Patch's armor
    moves the shape and takes it back in its NiSkinData. (The part file's
    own model has its shape's skin placed as a lone file is, mesh.py: its
    NiSkinData's transform is read again here.)"""
    data = part.nif.records[part.nif.records[shape.skin].data]
    post = Transform(tuple(data.rotation), tuple(data.translation), data.scale)
    above = Transform()
    at = part.parents.get(shape.index)
    while at is not None and filter_matches(part.nif.records[at].name, wanted):
        above = node_transform(part.nif.records[at]).then(above)
        at = part.parents.get(at)
    return above.then(node_transform(shape)).then(post).then(above.inverse())


def _rebind(shape_skin, part_bones, names: dict[str, int], bone) -> skin.ShapeSkin | None:
    """A part's skin bound to the skeleton's nodes of its bones' names. A
    bone the skeleton hasn't drops its weights (RigGeometry skips it)."""
    keep: dict[int, int] = {}  # the part's bone k -> its index in the new skin
    bones, to_bone = [], []
    for k, b in enumerate(shape_skin.bones):
        record = names.get(part_bones.names[b].lower())
        new = bone(record) if record is not None else None
        if new is None:
            continue
        keep[k] = len(bones)
        bones.append(new)
        to_bone.append(shape_skin.to_bone[k])
    if not bones:
        return None
    influences = [
        [(keep[k], w) for k, w in vertex if k in keep] for vertex in shape_skin.influences
    ]
    return skin.ShapeSkin(bones, to_bone, shape_skin.post, influences)

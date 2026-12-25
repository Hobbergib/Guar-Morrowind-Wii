"""Creatures' models, animations and collision boxes, as OpenMW picks them.

Objects::insertCreature draws a creature with the model
Misc::ResourceHelpers::correctActorModelPath gives (r\\xguar.nif when
r\\xguar.kf exists, else the record's own model), and CreatureAnimation adds
its animation sources in this order: xbase_anim.kf for a bipedal creature
(the skeletons, dremora and liches have no idle of their own), then the
model's own .kf if correctActorModelPath found one. The CharacterController
then plays groups from them (animset.py). Its size is its reference's scale
times its record's (Creature::adjustScale).

A creature whose record has no health starts dead: the CharacterController
plays a death ("swimdeath" if it's swimming and has one, else one of death1,
death2, ... at random) and it lies in the death's last pose. Guar shows that
pose (death1's where OpenMW picks at random: docs/status.md).

So a creature's model in the pack is the corrected one, and every creature
drawn with it shares it and its animation set.

Its collision box (PhysicsSystem::addActor, MWPhysics::Actor): the drawn
model's "Bounding Box" node, else the record's own model's, else the box
round the shape's collision triangles, standing on the creature's origin.
When the creature first comes within the actors' processing range, OpenMW
puts it on the ground (World::adjustPosition): 20 above where it is (or the
land), then the box traced down onto what's below, unless it flies or swims
(but the dead whose record is flagged persistent lie on the bottom, in a
death of the land's). The Wii does that (scene/actorsettle.c) with the box the
cell file gives.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass

import actorstats
import anim
from budget import model_pack_name
from esm import FLAG_PERSISTENT
from greetings import Hellos

XBASE_ANIM_KF = "meshes\\xbase_anim.kf"  # OpenMW's xbaseanimkf setting
CREATURE_BIPEDAL = 0x01  # ESM::Creature::Bipedal, in FLAG's low byte
CREATURE_FLIES = 0x20  # ESM::Creature::Flies
SWIM_HEIGHT_SCALE = 0.9  # fSwimHeightScale, unless the load order says


def game_path(model: str) -> str:
    """A record's MODL as the VFS names it ("meshes\\r\\guar.nif")."""
    path = model.replace("/", "\\").lower().lstrip("\\")
    return path if path.startswith("meshes\\") else "meshes\\" + path


def corrected_model(model: str, vfs) -> tuple[str, bool]:
    """correctActorModelPath: (the model to draw, whether it has its own
    .kf), from the record's model's game path."""
    folder, _, name = model.rpartition("\\")
    x_model = f"{folder}\\x{name}" if folder else "x" + name
    kf = x_model[:-4] + ".kf" if x_model.endswith(".nif") else x_model
    if kf in vfs:
        return x_model, True
    return model, False


def cell_water(header) -> float | None:
    """ESM::Cell::hasWater and its level: an exterior always has water (at
    0); an interior when its flags say so (0x02), at INTV's or WHGT's height
    (one that isn't a number: none, as OpenMW's endless height)."""
    data = header.first("DATA")
    flags = struct.unpack_from("<I", data.data)[0] if data and len(data.data) >= 4 else 0
    if not flags & 0x01:
        return 0.0
    if not flags & 0x02:
        return None
    level = 0.0
    for sub in header.subrecords:
        if sub.tag == "INTV" and len(sub.data) >= 4:
            level = float(struct.unpack_from("<i", sub.data)[0])
        elif sub.tag == "WHGT" and len(sub.data) >= 4:
            value = struct.unpack_from("<f", sub.data)[0]
            level = value if abs(value) < float("inf") else float("nan")
    return None if level != level else level


def swim_height_scale(world) -> float:
    """fSwimHeightScale, from the load order or OpenMW's default."""
    rec = world.get("GMST", "fSwimHeightScale")
    sub = rec.first("FLTV") if rec is not None else None
    if sub is not None and len(sub.data) >= 4:
        return struct.unpack_from("<f", sub.data)[0]
    return SWIM_HEIGHT_SCALE


@dataclass
class Creature:
    model: str  # the model drawn (game path): the corrected one
    plain: str  # the record's own model (game path)
    scale: float  # the record's (XSCL)
    flags: int  # FLAG's low byte
    dead: bool  # no health in its record
    sources: list[str]  # its .kf files, in OpenMW's order
    persistent: bool = False  # its record is flagged so: dead, it's long dead


class Creatures:
    """Every creature record with a model, and what OpenMW draws it with.
    Boxes and groups read the models' files (vfs), once each."""

    def __init__(self, world, vfs):
        self.vfs = vfs
        self.by_id: dict[str, Creature] = {}
        self.swim_scale = swim_height_scale(world)
        for key, (rec, _source) in world.records.items():
            if len(key) != 2 or key[0] != "CREA" or rec.deleted:
                continue
            modl = rec.string("MODL")
            if not modl:
                continue
            plain = game_path(modl)
            model, animated = corrected_model(plain, vfs)
            xscl = rec.first("XSCL")
            scale = struct.unpack_from("<f", xscl.data)[0] if xscl and len(xscl.data) >= 4 else 1.0
            flag = rec.first("FLAG")
            flags = (
                struct.unpack_from("<I", flag.data)[0] & 0xFF if flag and len(flag.data) >= 4 else 0
            )
            npdt = rec.first("NPDT")
            dead = (
                npdt is not None
                and len(npdt.data) >= 44
                and struct.unpack_from("<i", npdt.data, 40)[0] <= 0
            )
            files = []
            if flags & CREATURE_BIPEDAL and XBASE_ANIM_KF in vfs:
                files.append(XBASE_ANIM_KF)
            if animated:
                files.append(model[:-4] + ".kf")
            lasting = bool(rec.flags & FLAG_PERSISTENT)
            self.by_id[key[1]] = Creature(model, plain, scale, flags, dead, files, lasting)
        self._boxes: dict[tuple[str, str], tuple | None] = {}
        speeds, hellos = actorstats.settings(world), Hellos(world)
        self.stats = {}
        for obj in self.by_id:
            rec = world.get("CREA", obj)
            self.stats[obj] = hellos.add(actorstats.creature_stats(world, speeds, rec, obj), rec)

    def box(self, obj: str):
        """(half extents, center) of the creature's collision box, unscaled,
        or None (OpenMW has no collision for it then)."""
        c = self.by_id[obj]
        key = (c.model, c.plain)
        if key not in self._boxes:
            self._boxes[key] = actor_shape(self.vfs, c.model, c.plain)
        return self._boxes[key]

    def swimming(self, obj: str, z: float, ref_scale: float, water: float | None) -> bool:
        """World::isSwimming where it's placed: fSwimHeightScale of its height
        above its feet is below the water."""
        if water is None:
            return False
        box = self.box(obj)
        half_z = box[0][2] if box else 0.0
        height = 2.0 * half_z * ref_scale * self.by_id[obj].scale
        return z + self.swim_scale * height < water

    def settles(self, obj: str, z: float, ref_scale: float, water: float | None) -> bool:
        """Whether World::adjustPosition traces it down onto the ground where
        it's placed: it has a box, and it doesn't fly (the dead don't) or swim
        (the long dead don't). The Wii works it out again for the living, who
        may have moved."""
        c = self.by_id[obj]
        flies = bool(c.flags & CREATURE_FLIES) and not c.dead
        if self.box(obj) is None or flies:
            return False
        return (c.dead and c.persistent) or not self.swimming(obj, z, ref_scale, water)

    def pack_name(self, obj: str) -> str:
        return model_pack_name(self.by_id[obj].model)

    def sources(self) -> dict[str, list[str]]:
        """Model (game path) -> the .kf files it's animated from. A model two
        creatures would animate from different files keeps the first
        record's (none does in the game)."""
        out: dict[str, list[str]] = {}
        for c in self.by_id.values():
            if c.sources:
                out.setdefault(c.model, c.sources)
        return out


def read_kf(vfs, name: str):
    from nif import NifError, read_nif

    try:
        return anim.read_kf(read_nif(vfs.read(name), name))
    except (OSError, KeyError, NifError):
        return None


def actor_shape(vfs, model: str, plain: str):
    """PhysicsSystem::addActor and MWPhysics::Actor's box: the drawn model's
    "Bounding Box", else (one drawn with its x model) the record's own
    model's; without one, the box round that shape's collision triangles,
    its center straight above the origin by half its height. (half
    extents, center), or None."""
    from collision import actor_box, collision_mesh
    from nif import NifError, read_nif

    def load(name):
        try:
            return read_nif(vfs.read(name), name)
        except (OSError, KeyError, NifError):
            return None

    nif = load(model)
    box = actor_box(nif) if nif is not None else None
    if box is None and model != plain:
        nif = load(plain)
        box = actor_box(nif) if nif is not None else None
    if box is not None:
        return box
    mesh = collision_mesh(nif) if nif is not None else None
    if mesh is None or not mesh.vertices:
        return None
    lo = [min(v[k] for v in mesh.vertices) for k in range(3)]
    hi = [max(v[k] for v in mesh.vertices) for k in range(3)]
    half = tuple((hi[k] - lo[k]) / 2 for k in range(3))
    if not any(half):
        return None
    return half, (0.0, 0.0, half[2])

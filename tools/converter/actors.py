"""Creatures' models and animations, as OpenMW picks them.

Objects::insertCreature draws a creature with the model
Misc::ResourceHelpers::correctActorModelPath gives (r\\xguar.nif when
r\\xguar.kf exists, else the record's own model), and CreatureAnimation adds
its animation sources in this order: xbase_anim.kf for a bipedal creature
(the skeletons, dremora and liches have no idle of their own), then the
model's own .kf if correctActorModelPath found one. The CharacterController
then plays the "idle" group, looping (anim.actor_animation).

So a creature's model in the pack is the corrected one, converted with its
idle (pack build), and every creature placed with that model shares it.
Its size is its reference's scale times its record's (Creature::adjustScale).
"""

from __future__ import annotations

import struct

from budget import model_pack_name

XBASE_ANIM_KF = "meshes\\xbase_anim.kf"  # OpenMW's xbaseanimkf setting
CREATURE_BIPEDAL = 0x01  # ESM::Creature::Bipedal, in FLAG's low byte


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


def creature_animations(world, vfs) -> tuple[dict[str, tuple[str, float]], dict[str, list[str]]]:
    """For every creature record with a model: (creature ID, lowercase ->
    (its model's pack name, the corrected one; its record's scale)), and
    (that model's game path -> the .kf files its animation comes from, in
    order), for the models that have any. A model two creatures would
    animate from different files keeps the first record's (none does in the
    game)."""
    models: dict[str, tuple[str, float]] = {}
    sources: dict[str, list[str]] = {}
    for key, (rec, _source) in world.records.items():
        if len(key) != 2 or key[0] != "CREA" or rec.deleted:
            continue
        modl = rec.string("MODL")
        if not modl:
            continue
        model, animated = corrected_model(game_path(modl), vfs)
        xscl = rec.first("XSCL")
        scale = struct.unpack_from("<f", xscl.data)[0] if xscl and len(xscl.data) >= 4 else 1.0
        models[key[1]] = (model_pack_name(model), scale)
        flag = rec.first("FLAG")
        flags = struct.unpack_from("<I", flag.data)[0] & 0xFF if flag and len(flag.data) >= 4 else 0
        files = []
        if flags & CREATURE_BIPEDAL and XBASE_ANIM_KF in vfs:
            files.append(XBASE_ANIM_KF)
        if animated:
            files.append(model[:-4] + ".kf")
        if files:
            sources.setdefault(model, files)
    return models, sources

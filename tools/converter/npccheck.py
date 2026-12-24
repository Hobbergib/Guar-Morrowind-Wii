"""Checks every dressed NPC in a pack without visiting them in the game
(`guarconv npcs check`), and draws them on pages of pictures (`--sheets`).

The check reads each NPC's model from the pack, as the Wii reads it, and
poses it at the start of its idle (a dead one: in its death's last pose),
as scene/model.c does. Each vertex should sit near the bone that moves it
most: a piece far from its bone is drawn in the wrong place (the Morrowind
Optimization Patch's gauntlets before #65: under the floor, or hanging at
the knee). How near is the game's own: BONE_REACH is how far the game's
own clothes and armor reach from each bone, measured on a pack of the game
alone (`npcs check --measure`), with room to spare.
"""

from __future__ import annotations

import html
import math
import os
from dataclasses import dataclass, field
from types import SimpleNamespace

import anim
import animset
import skin
from mesh import ATTR_MATRIX, GxModel, read_gmd

NPC_MODELS = "meshes/npcs/"

# How far (game units) the game's own clothes and armor reach from the
# bone that moves them most, on a pack of the game alone (Morrowind,
# Tribunal, Bloodmoon: every placed NPC's look, measured with `npcs check
# --measure`), rounded up, a bone and its mirror the same. Farther, with
# SPARE's room on top, means a piece is in the wrong place.
BONE_REACH = {
    "bip01 spine": 80,
    "bip01 pelvis": 76,
    "bip01 r thigh": 74,
    "bip01 l thigh": 74,
    "bip01 r calf": 53,
    "bip01 l calf": 53,
    "shield bone": 47,
    "right ankle": 37,
    "left ankle": 37,
    "right clavicle": 35,
    "left clavicle": 35,
    "right upper leg": 30,
    "left upper leg": 30,
    "bip01 spine1": 28,
    "head": 27,
    "right foot": 25,
    "left foot": 25,
    "bip01 l forearm": 25,
    "bip01 r forearm": 25,
    "bip01 l upperarm": 23,
    "right upper arm": 22,
    "left upper arm": 22,
    "bip01 r foot": 22,
    "bip01 l foot": 22,
    "bip01 r upperarm": 23,
    "bip01 spine2": 20,
    "left wrist": 19,
    "right wrist": 19,
    "bip01 l clavicle": 19,
    "bip01 r clavicle": 19,
    "bip01 tail": 18,
    "bip01 neck": 17,
    "bip01 l toe0": 17,
    "bip01 r toe0": 17,
    "bip01 tail1": 16,
    "groin": 15,
    "bip01 tail2": 15,
    "right knee": 14,
    "left knee": 14,
    "bip01 tail3": 14,
    "bip01 head": 13,
    "left forearm": 11,
    "right forearm": 11,
    "bip01 r hand": 9,
    "bip01 l hand": 9,
    "neck": 8,
    "bip01 r finger21": 7,
    "bip01 l finger21": 7,
    "bip01 l finger2": 6,
    "bip01 r finger2": 6,
    "bip01 r finger11": 5,
    "bip01 l finger11": 5,
    "bip01 l finger01": 5,
    "bip01 r finger01": 5,
    "bip01 r finger1": 4,
    "bip01 l finger1": 4,
    "bip01 r finger0": 3,
    "bip01 l finger0": 3,
}
# Bones not measured above (none of the game's own NPCs' clothes hang on them).
OTHER_REACH = 40
SPARE = 1.25  # room on top of the game's own reach
# A mod may tie a piece to a nearby bone of its own choosing (the patch
# ties a helmet to Bip01 Head, 12 units long, not Head): no bone allows
# less than this. The patch's gauntlets before #65 were 40 and 110 off.
MIN_REACH = 24


def reach_limit(bone: str) -> float:
    """How far a vertex may be from the bone that moves it most."""
    return max(BONE_REACH.get(bone.lower(), OTHER_REACH), MIN_REACH) * SPARE


def _bone_worlds(section: dict, locals_: list[list[float]]) -> list[list[float]]:
    world: list[list[float]] = []
    for bone, local in zip(section["bones"], locals_):
        p = bone["parent"]
        world.append(skin.mat_mul(world[p], local) if p >= 0 else local)
    return world


@dataclass
class Reach:
    """The farthest a batch's vertices are from their bones, by bone."""

    bone: str
    texture: str
    distance: float


def reaches(model: GxModel, moves: animset.AnimSet | None = None) -> list[Reach]:
    """For each skinned batch and bone: how far its farthest vertex is from
    the bone that moves it most, posed as the Wii poses it as its idle
    starts (moves: its animation set), or at rest."""
    section = model.skin
    if section is None:
        return []
    idle = moves.group("idle") if moves is not None else None
    if idle is not None:
        locals_ = animset.bone_locals(section, model.set_map, moves, idle, 0.0)
    else:
        locals_ = anim.bone_locals(section, model.animation, 0.0)
    worlds = _bone_worlds(section, locals_)
    envelopes = skin.envelope_matrices(section, locals_)
    # Each envelope's main bone: its heaviest binding's (the first if tied).
    main = []
    for env in section["envelopes"]:
        binding, _ = max(env, key=lambda bw: bw[1]) if env else (0, 0)
        main.append(section["bindings"][binding]["bone"] if env else -1)
    out: dict[tuple[str, str], Reach] = {}
    for batch in model.batches:
        if not batch.attributes & ATTR_MATRIX:
            continue
        texture = batch.material.texture or "(no texture)"
        seen = set()
        for c in batch.indices:
            if c[:2] in seen:
                continue
            seen.add(c[:2])
            env = batch.palette[c[0] // 3]
            bone = main[env]
            if bone < 0:
                continue
            p = model.positions[c[1]]
            p = tuple(model.center[k] + p[k] * model.scale for k in range(3))
            v = skin.apply(envelopes[env], p)
            m = worlds[bone]
            d = math.dist(v, (m[3], m[7], m[11]))
            name = section["bones"][bone]["name"]
            key = (name, texture)
            if key not in out or d > out[key].distance:
                out[key] = Reach(name, texture, d)
    return list(out.values())


@dataclass
class Problem:
    model: str
    bone: str
    texture: str
    distance: float
    limit: float


def set_of(reader, model: GxModel, seen: dict[str, animset.AnimSet]) -> animset.AnimSet | None:
    """The model's animation set, from the pack (each read once, in seen)."""
    if not model.set_name:
        return None
    if model.set_name not in seen:
        seen[model.set_name] = animset.unpack_set(reader.read(model.set_name))
    return seen[model.set_name]


def check_model(model: GxModel, name: str, moves: animset.AnimSet | None = None) -> list[Problem]:
    """The pieces of one NPC model drawn too far from their bones."""
    return [
        Problem(name, r.bone, r.texture, r.distance, reach_limit(r.bone))
        for r in reaches(model, moves)
        if r.distance > reach_limit(r.bone)
    ]


@dataclass
class Placed:
    """Who wears a look, and where to find them."""

    npc_id: str
    name: str
    cell: str
    go: str  # the console command to get there


@dataclass
class Report:
    models: int = 0
    problems: list[Problem] = field(default_factory=list)
    errors: list[tuple[str, str]] = field(default_factory=list)


def npc_models(reader) -> list[str]:
    return sorted(e.name for e in reader.entries if e.name.startswith(NPC_MODELS))


def check_pack(reader, names: list[str] | None = None) -> Report:
    report = Report()
    sets: dict[str, animset.AnimSet] = {}
    for name in names if names is not None else npc_models(reader):
        report.models += 1
        try:
            model = read_gmd(reader.read(name), name)
            report.problems += check_model(model, name, set_of(reader, model, sets))
        except Exception as e:  # a damaged model is a finding too
            report.errors.append((name, str(e)))
    return report


def measure(reader) -> dict[str, float]:
    """The farthest any vertex is from its main bone, by bone, over every
    NPC model in the pack: BONE_REACH, from a pack of the game alone."""
    out: dict[str, float] = {}
    sets: dict[str, animset.AnimSet] = {}
    for name in npc_models(reader):
        model = read_gmd(reader.read(name), name)
        for r in reaches(model, set_of(reader, model, sets)):
            key = r.bone.lower()
            out[key] = max(out.get(key, 0.0), r.distance)
    return out


def who_wears(world, people, cell_label) -> dict[str, list[Placed]]:
    """Pack model name -> the placed NPCs drawn with it. cell_label: a
    cell's (name for people, console command to go there)."""
    out: dict[str, list[Placed]] = {}
    seen = set()
    for header, obj, _z, _ref_scale in people.placed(world):
        model = people.by_id[obj].look.pack_name()
        if (model, obj) in seen:
            continue
        seen.add((model, obj))
        rec = world.get("NPC_", obj)
        name = (rec.string("FNAM") if rec is not None else None) or obj
        label, go = cell_label(SimpleNamespace(header=header))
        out.setdefault(model, []).append(Placed(obj, name, label, go))
    return out


# ---- picture sheets ---------------------------------------------------------

SHEET_CSS = """
body { background: #1d1f24; color: #ddd; font: 14px sans-serif; margin: 16px; }
h1 { font-size: 20px; }
.grid { display: flex; flex-wrap: wrap; gap: 8px; }
figure { margin: 0; width: 180px; background: #2a2d34; padding: 4px; border-radius: 4px; }
figure.bad { outline: 3px solid #e0533d; }
figure img { width: 180px; height: 270px; display: block; }
figcaption { font-size: 12px; line-height: 1.3; word-wrap: break-word; }
code { color: #9fd3ff; }
.why { color: #ff9b8a; }
nav a { color: #9fd3ff; margin-right: 8px; }
"""

PER_PAGE = 120
PICTURE = (180, 270)
FRONT = (0.35, 1.0, 0.25)  # actors face +y


def render_one(job: tuple[str, str, str]) -> tuple[str, str | None]:
    """Draws one NPC model to a PNG: (model name, error or None)."""
    from pack import PackReader
    from render import render
    from texture import decode_gx_level, read_gtx, write_png

    pack_path, name, out = job
    reader = _reader(pack_path, PackReader)
    textures: dict[str, tuple | None] = {}

    def load_texture(tex: str):
        if tex not in textures:
            textures[tex] = None
            if reader.find(tex) is not None:
                try:
                    textures[tex] = decode_gx_level(read_gtx(reader.read(tex), tex), 0)
                except Exception:
                    pass
        return textures[tex]

    try:
        model = read_gmd(reader.read(name), name)
        w, h = PICTURE
        with open(out, "wb") as f:
            f.write(write_png(w, h, render(model, w, h, load_texture, FRONT)))
    except Exception as e:
        return name, str(e)
    return name, None


_READERS: dict[str, object] = {}


def _reader(path: str, cls):
    if path not in _READERS:
        _READERS[path] = cls(path)
    return _READERS[path]


def picture_name(model: str) -> str:
    return model[len(NPC_MODELS) :].replace("/", "_")[: -len(".gmd")] + ".png"


def write_sheets(
    out_dir: str,
    models: list[str],
    wearers: dict[str, list[Placed]],
    problems: dict[str, list[Problem]],
) -> list[str]:
    """index.html (and page2.html, ...) with every model's picture, the
    ones with problems first; returns the pages written."""
    order = sorted(models, key=lambda m: (m not in problems, _sort_name(m, wearers)))
    pages = [order[i : i + PER_PAGE] for i in range(0, len(order), PER_PAGE)] or [[]]
    names = ["index.html"] + [f"page{i}.html" for i in range(2, len(pages) + 1)]
    nav = " ".join(f'<a href="{n}">{i + 1}</a>' for i, n in enumerate(names))
    for page, file_name in zip(pages, names):
        cards = []
        for m in page:
            people = wearers.get(m, [])
            first = people[0] if people else None
            title = html.escape(first.name if first else "(no placed NPC)")
            more = f" and {len(people) - 1} more" if len(people) > 1 else ""
            lines = [f"<b>{title}</b>{more}"]
            if first:
                lines.append(f"<code>{html.escape(first.npc_id)}</code>")
                lines.append(html.escape(first.cell))
                lines.append(f"<code>{html.escape(first.go)}</code>")
            for p in problems.get(m, []):
                lines.append(
                    f'<span class="why">{html.escape(p.texture)} is {p.distance:.0f} from '
                    f"{html.escape(p.bone)} (at most {p.limit:.0f})</span>"
                )
            lines.append(f"<small>{html.escape(m[len(NPC_MODELS) :])}</small>")
            bad = ' class="bad"' if m in problems else ""
            cards.append(
                f'<figure{bad}><img loading="lazy" src="{picture_name(m)}" alt="">'
                f"<figcaption>{'<br>'.join(lines)}</figcaption></figure>"
            )
        n_bad = sum(1 for m in models if m in problems)
        doc = (
            "<!doctype html><meta charset=utf-8><title>Guar NPCs</title>"
            f"<style>{SHEET_CSS}</style><h1>Every NPC in the pack: {len(models)} looks, "
            f"{n_bad} with a piece out of place (outlined, first)</h1>"
            f"<nav>Pages: {nav}</nav><div class=grid>{''.join(cards)}</div><nav>Pages: {nav}</nav>"
        )
        with open(os.path.join(out_dir, file_name), "w", encoding="utf-8") as f:
            f.write(doc)
    return names


def _sort_name(model: str, wearers: dict[str, list[Placed]]) -> str:
    people = wearers.get(model)
    return (people[0].name.lower() if people else "~") + model

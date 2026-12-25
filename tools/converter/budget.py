"""The budget report: what each cell costs the Wii.

For every cell in the merged world, from the objects placed in it:

* memory: the converted models and textures it needs, each counted once
  (the pack's sizes), and its land's ground textures: what the Wii's shared
  asset cache (scene/assets.h) holds for it;
* draw calls: one per batch (material) per placed object, with no
  merging yet, as the Wii would draw it today;
* triangles: the same, per placed object.

Exterior cells are loaded 3x3 around the player (see "Streaming" in
docs/soul.md), so each exterior cell also gets its 3x3 neighborhood's
memory (files shared between cells counted once, as the asset cache holds
them), draw calls, and triangles (all nine drawn, before any culling). On
the Wii each exterior cell's own data loads into a slot (world/cellslots.c),
so each also gets what its slot holds: its cell and land files,
allowances for the land's mesh and the cell's tables, and what the
creatures and people in it need to move.

Not counted yet: objects whose models don't convert yet (skinned creatures
and NPCs, particles), and the world records themselves.
The report lists those references separately so the gap is visible.

For one place, models_in() lists the models that make up its triangles,
the most first (budget --cell): what to simplify when a place is too heavy.
"""

from __future__ import annotations

from dataclasses import dataclass, field

import actorstats
from esm import cell_key
from mesh import gmd_summary, gmd_vertices_sent
from pack import PackReader
from terrain import gtr_textures

# The Wii's memory for cells. Nine slots (CELLSLOTS_SLOT_SIZE in
# world/cellslots.h), one per exterior cell of the 3x3, each holding the
# cell's file and its land's, the land's mesh, built when it loads
# (positions and display lists, measured at about 120 KB for a test cell;
# more texture blends make more lists), and the cell's tables (the models'
# and textures' ids, the lights, the land's batches). With someone in it, also
# a copy of its placed objects (GclRef in scene/gcl.h, CellSolid in
# scene/cell.h), and each actor's state (Actor in scene/actors.c, which
# checks that this is enough) and pose (a SkinMtx an envelope). And the asset cache
# (ASSETS_REGION_SIZE in scene/assets.h), holding the models and textures
# of the whole 3x3, or of an interior, each once.
SLOT_SIZE = 1024 * 1024
SLOT_LAND_MESH = 192 * 1024
SLOT_TABLES = 16 * 1024
SLOT_MOVED = 80 + 4
SLOT_ACTOR = 832
SLOT_TASK = 88
SLOT_ENVELOPE = 48
CACHE_SIZE = 18 * 1024 * 1024


@dataclass
class ModelCost:
    size: int  # bytes of the .gmd
    batches: int
    triangles: int
    textures: list[str]  # pack names of its textures
    vertices: int = 0  # sent to the GPU by its display lists (strips share them)
    skinned: bool = False  # actors using it aren't placed yet (cells.build_cells)...
    anim_set: str = ""  # ...unless it has an animation set (animset.py): its pack name
    envelopes: int = 0  # how many matrices a pose of it has (skin.py)


@dataclass
class CellCost:
    key: tuple
    label: str
    command: str
    refs: int = 0
    drawn: int = 0  # references with a converted model
    not_converted: int = 0  # references whose model doesn't convert yet
    no_model: int = 0  # references to things without a model (leveled lists, markers)
    models: set[str] = field(default_factory=set)
    model_copies: dict[str, int] = field(default_factory=dict)  # placed copies of each
    textures: set[str] = field(default_factory=set)
    draw_calls: int = 0
    triangles: int = 0
    memory: int = 0  # models + textures (ground textures too), each once
    memory_3x3: int = 0  # exterior cells: the 3x3 neighborhood's
    memory_slot: int = 0  # exterior cells: what its slot on the Wii holds
    draw_calls_3x3: int = 0  # exterior cells: drawing all nine (no culling)
    triangles_3x3: int = 0


def model_pack_name(model: str) -> str:
    """A record's MODL ("x\\ex_a.nif") as the pack names it ("meshes/x/ex_a.gmd")."""
    path = model.replace("\\", "/").lower().lstrip("/")
    if path.startswith("meshes/"):
        path = path[len("meshes/") :]
    stem = path.rsplit(".", 1)[0] if "." in path else path
    return f"meshes/{stem}.gmd"


def model_costs(reader: PackReader) -> dict[str, ModelCost]:
    from cells import model_envelopes, model_set, model_skinned  # cells imports this module

    costs = {}
    for entry in reader.entries:
        if entry.name.endswith(".gmd"):
            data = reader.read(entry.name)
            batches, triangles, textures = gmd_summary(data, entry.name)
            vertices = gmd_vertices_sent(data, entry.name)
            costs[entry.name] = ModelCost(
                entry.size,
                batches,
                triangles,
                textures,
                vertices,
                model_skinned(data),
                model_set(data),
                model_envelopes(data),
            )
    return costs


def object_models(world) -> dict[str, str]:
    """Object ID (lowercase) -> its model's pack name, for every record with
    a model."""
    out = {}
    for key, (rec, _source) in world.records.items():
        if len(key) != 2 or not isinstance(key[1], str):
            continue
        model = rec.string("MODL")
        if model:
            out[key[1]] = model_pack_name(model)
    return out


def actor_model(model_name: str, models: dict[str, ModelCost]) -> str:
    """The model an actor is drawn with: its corrected one (actors.py's
    "x" model) where the pack converted that with an animation set."""
    folder, _, name = model_name.rpartition("/")
    corrected = f"{folder}/x{name}"
    found = models.get(corrected)
    return corrected if found is not None and found.anim_set else model_name


def actors_room(gcl: bytes, models: dict[str, ModelCost]) -> int:
    """What the creatures and people in a cell add to its slot."""
    from cells import read_gcl  # cells imports this module

    cell = read_gcl(gcl)
    if not cell["actors"]:
        return 0
    room = len(cell["refs"]) * SLOT_MOVED + len(cell["actors"]) * SLOT_ACTOR
    room += sum(max(1, len(a["packages"])) * SLOT_TASK for a in cell["actors"])
    for name, first, count in cell["models"]:
        here = sum(first <= a["ref"] < first + count for a in cell["actors"])
        room += here * SLOT_ENVELOPE * (models[name].envelopes if name in models else 0)
    return room


def cell_costs(world, reader: PackReader, label_of, models=None) -> list[CellCost]:
    """label_of(cell) -> (label, console command). models: model_costs(reader),
    if already read."""
    from cells import ACTOR_TYPES  # cells imports this module

    if models is None:
        models = model_costs(reader)
    sizes = {e.name: e.size for e in reader.entries}
    objects = object_models(world)
    actors = {k[1] for k in world.records if len(k) == 2 and k[0] in ACTOR_TYPES}
    cells = []
    for cell in world.cells.values():
        key = cell_key(cell.header)
        if key is None:
            continue
        label, command = label_of(cell)
        cost = CellCost(key, label, command)
        for ref_id, ref in cell.refs.items():
            if any(s.tag == "DELE" for s in ref.subrecords):
                continue
            name = next((s.zstring() for s in ref.subrecords if s.tag == "NAME"), "").lower()
            name = actorstats.placed_creature(world, ref_id, name)
            if not name:
                continue  # a levelled list, and nobody this time
            cost.refs += 1
            model_name = objects.get(name)
            if model_name is None:
                cost.no_model += 1
                continue
            if name in actors:
                model_name = actor_model(model_name, models)
            model = models.get(model_name)
            if model is None or (model.skinned and name in actors and not model.anim_set):
                cost.not_converted += 1
                continue
            cost.drawn += 1
            cost.draw_calls += model.batches
            cost.triangles += model.triangles
            cost.models.add(model_name)
            cost.model_copies[model_name] = cost.model_copies.get(model_name, 0) + 1
            cost.textures.update(model.textures)
            if name in actors and model.anim_set:
                cost.models.add(model.anim_set)  # in memory once, like a model
        if key[1] == "ext":
            land = reader.find(f"terrain/{key[2]},{key[3]}.gtr")
            if land is not None:
                cost.textures.update(t for t in gtr_textures(reader.read(land.name)) if t)
        cost.memory = _memory(cost.models, cost.textures, sizes)
        cells.append(cost)

    exteriors = {c.key[2:]: c for c in cells if c.key[1] == "ext"}
    for (x, y), cell in exteriors.items():
        models_3x3, textures_3x3 = set(), set()
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                near = exteriors.get((x + dx, y + dy))
                if near is not None:
                    models_3x3 |= near.models
                    textures_3x3 |= near.textures
                    cell.draw_calls_3x3 += near.draw_calls
                    cell.triangles_3x3 += near.triangles
        cell.memory_3x3 = _memory(models_3x3, textures_3x3, sizes)
        land = sizes.get(f"terrain/{x},{y}.gtr", 0)
        gcl = f"cells/ext/{x},{y}.gcl"
        cell.memory_slot = (
            sizes.get(gcl, 0)
            + land
            + (SLOT_LAND_MESH if land else 0)
            + SLOT_TABLES
            + (actors_room(reader.read(gcl), models) if gcl in sizes else 0)
        )
    return cells


def models_in(
    cells: list[CellCost], cell: CellCost, models: dict[str, ModelCost]
) -> list[tuple[str, int, ModelCost]]:
    """The models placed in an interior, or in the 3x3 around an exterior
    (all nine cells, as the Wii loads them): (pack name, copies, cost), the
    most triangles first."""
    places = [cell]
    if cell.key[1] == "ext":
        exteriors = {c.key[2:]: c for c in cells if c.key[1] == "ext"}
        x, y = cell.key[2:]
        places = [
            exteriors[(x + dx, y + dy)]
            for dx in (-1, 0, 1)
            for dy in (-1, 0, 1)
            if (x + dx, y + dy) in exteriors
        ]
    copies: dict[str, int] = {}
    for place in places:
        for name, count in place.model_copies.items():
            copies[name] = copies.get(name, 0) + count
    rows = [(name, count, models[name]) for name, count in copies.items()]
    rows.sort(key=lambda row: (-row[1] * row[2].triangles, row[0]))
    return rows


def _memory(models: set[str], textures: set[str], sizes: dict[str, int]) -> int:
    return sum(sizes.get(m, 0) for m in models) + sum(sizes.get(t, 0) for t in textures)


def percentile(values: list[int], fraction: float) -> int:
    if not values:
        return 0
    ordered = sorted(values)
    return ordered[min(len(ordered) - 1, int(fraction * len(ordered)))]

"""The budget report: what each cell costs the Wii.

For every cell in the merged world, from the objects placed in it:

* memory: the converted models and textures it needs, each counted once
  (the pack's sizes), which is what a cell's arena and the shared asset
  cache would hold;
* draw calls: one per batch (material) per placed object, with no
  merging yet, as the Wii would draw it today;
* triangles: the same, per placed object.

Exterior cells are loaded 3x3 around the player (see "Streaming" in
docs/soul.md), so each exterior cell also gets its 3x3 neighborhood's
memory (assets shared between cells counted once), draw calls, and
triangles (all nine drawn, before any culling). On the Wii each exterior
cell loads into a slot of its own (world/cellslots.c), so each also gets
what its slot holds: its models and textures, its cell and land files, and
an allowance for the land's mesh and the cell's tables.

Not counted yet: objects whose models don't convert yet (skinned creatures
and NPCs, particles), the world records themselves, and terrain (LAND)
except in the slot figure.
The report lists those references separately so the gap is visible.
"""

from __future__ import annotations

from dataclasses import dataclass, field

from esm import cell_key
from mesh import gmd_summary
from pack import PackReader

# The Wii's exterior cell slots (CELLSLOTS_SLOT_SIZE in world/cellslots.h),
# and what a slot holds besides the files: the land's mesh, built when it
# loads (positions and display lists, measured at about 110 KB for a test
# cell; more texture blends make more lists), and the cell's tables (the
# texture cache's 48 KB, the models, the lights).
SLOT_SIZE = 4 * 1024 * 1024
SLOT_LAND_MESH = 192 * 1024
SLOT_TABLES = 64 * 1024


@dataclass
class ModelCost:
    size: int  # bytes of the .gmd
    batches: int
    triangles: int
    textures: list[str]  # pack names of its textures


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
    textures: set[str] = field(default_factory=set)
    draw_calls: int = 0
    triangles: int = 0
    memory: int = 0  # models + textures, each once
    memory_3x3: int = 0  # exterior cells: the 3x3 neighborhood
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
    costs = {}
    for entry in reader.entries:
        if entry.name.endswith(".gmd"):
            batches, triangles, textures = gmd_summary(reader.read(entry.name), entry.name)
            costs[entry.name] = ModelCost(entry.size, batches, triangles, textures)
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


def cell_costs(world, reader: PackReader, label_of) -> list[CellCost]:
    """label_of(cell) -> (label, console command)."""
    models = model_costs(reader)
    sizes = {e.name: e.size for e in reader.entries}
    objects = object_models(world)
    cells = []
    for cell in world.cells.values():
        key = cell_key(cell.header)
        if key is None:
            continue
        label, command = label_of(cell)
        cost = CellCost(key, label, command)
        for ref in cell.refs.values():
            if any(s.tag == "DELE" for s in ref.subrecords):
                continue
            cost.refs += 1
            name = next((s.zstring() for s in ref.subrecords if s.tag == "NAME"), "").lower()
            model_name = objects.get(name)
            if model_name is None:
                cost.no_model += 1
                continue
            model = models.get(model_name)
            if model is None:
                cost.not_converted += 1
                continue
            cost.drawn += 1
            cost.draw_calls += model.batches
            cost.triangles += model.triangles
            cost.models.add(model_name)
            cost.textures.update(model.textures)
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
        cell.memory_slot = (
            cell.memory
            + sizes.get(f"cells/ext/{x},{y}.gcl", 0)
            + land
            + (SLOT_LAND_MESH if land else 0)
            + SLOT_TABLES
        )
    return cells


def _memory(models: set[str], textures: set[str], sizes: dict[str, int]) -> int:
    return sum(sizes.get(m, 0) for m in models) + sum(sizes.get(t, 0) for t in textures)


def percentile(values: list[int], fraction: float) -> int:
    if not values:
        return 0
    ordered = sorted(values)
    return ordered[min(len(ordered) - 1, int(fraction * len(ordered)))]

"""The tree of a cell's solid objects, in its .gcl file (docs/formats.md).

Each step the player or an actor takes needs what's solid near it: outside,
some 20 triangles among the 2,500 objects of nine cells. The engine goes down
these trees to them (source/scene/celltree.c), as it goes down a model's own
to its triangles (collision.py, whose nodes these are).

What's in one: every placed object with collision triangles, by the box round
them as it's placed; and the doors without any, by their sphere, as they're
faced all the same (scene/cellcollide.c's cell_ray). Items and actors aren't:
nothing walks into an item, and an actor is met by its own box.
"""

from __future__ import annotations

import math
import struct
from dataclasses import dataclass

from collision import NODE, SECTION_HEADER
from mesh import GMD_HEADER

# center x y z and scale (a step in units), nodes, things, and the offsets in
# the file of the nodes and of the things: 32 bytes
TREE = struct.Struct(">3ff4I")
THING = struct.Struct(">HH")  # a placed object, and its model's place in the cell
LEAF = 2  # at most this many objects in a leaf
STEPS = 32000  # each way from the center: 16 bits, with room to round
# Units more round each box than the sums say: the engine's are of floats,
# far from the middle of the world.
SPARE = 0.1
MAX_THINGS = 0xFFFF // 2  # nodes are counted in 16 bits

Vector = tuple[float, float, float]


@dataclass(frozen=True)
class Solid:
    ref: int  # its index in the placed objects
    model: int  # its model's in the cell's models
    lo: Vector
    hi: Vector


def model_box(gmd: bytes) -> tuple[Vector, Vector] | None:
    """The box round a .gmd's collision triangles, in the model's own space:
    its middle and half its size. None: it has none."""
    fields = GMD_HEADER.unpack_from(gmd)
    at, size = fields[18], fields[19]
    if not size:
        return None
    header = SECTION_HEADER.unpack_from(gmd, at)
    center, scale, nodes_at = header[0:3], header[3], header[14]
    root = NODE.unpack_from(gmd, at + nodes_at)
    lo, hi = root[0:3], root[3:6]
    return (
        tuple(center[k] + scale * (lo[k] + hi[k]) / 2 for k in range(3)),
        tuple(scale * (hi[k] - lo[k]) / 2 for k in range(3)),
    )


def placed_box(matrix, box: tuple[Vector, Vector]) -> tuple[Vector, Vector]:
    """The box round that box, placed by a 3 x 4 matrix: its corners."""
    (c, h), lo, hi = box, [], []
    for row in matrix:
        at = row[0] * c[0] + row[1] * c[1] + row[2] * c[2] + row[3]
        reach = abs(row[0]) * h[0] + abs(row[1]) * h[1] + abs(row[2]) * h[2]
        lo.append(at - reach)
        hi.append(at + reach)
    return tuple(lo), tuple(hi)


def sphere_box(center: Vector, radius: float) -> tuple[Vector, Vector]:
    radius = abs(radius)
    return tuple(c - radius for c in center), tuple(c + radius for c in center)


def _bounds(solids: list[Solid]) -> tuple[Vector, Vector]:
    return (
        tuple(min(s.lo[k] for s in solids) for k in range(3)),
        tuple(max(s.hi[k] for s in solids) for k in range(3)),
    )


def pack_tree(solids: list[Solid], offset: int) -> bytes:
    """The tree, for offset in the file: split at the median along the
    longest side of the objects' middles' box, depth first (an inner node's
    first child follows it)."""
    if not solids or len(solids) > MAX_THINGS:
        return b""
    lo, hi = _bounds(solids)
    # as floats, as the engine will read them
    center = struct.unpack(">3f", struct.pack(">3f", *((lo[k] + hi[k]) / 2 for k in range(3))))
    reach = max(max(hi[k] - center[k], center[k] - lo[k]) for k in range(3)) + SPARE
    scale = struct.unpack(">f", struct.pack(">f", reach / STEPS))[0]
    nodes: list[tuple] = []
    order: list[Solid] = []

    def build(part: list[Solid]) -> int:
        at = len(nodes)
        lo, hi = _bounds(part)
        box = [math.floor((lo[k] - SPARE - center[k]) / scale) for k in range(3)]
        box += [math.ceil((hi[k] + SPARE - center[k]) / scale) for k in range(3)]
        nodes.append(())
        if len(part) <= LEAF:
            nodes[at] = (*box, len(order), len(part))
            order.extend(part)
            return at
        middles = [[s.lo[k] + s.hi[k] for s in part] for k in range(3)]
        spans = [max(m) - min(m) for m in middles]
        k = spans.index(max(spans))
        part = sorted(part, key=lambda s: s.lo[k] + s.hi[k])
        build(part[: len(part) // 2])
        nodes[at] = (*box, build(part[len(part) // 2 :]), 0)
        return at

    build(solids)
    nodes_at = offset + TREE.size
    out = bytearray(
        TREE.pack(
            *center, scale, len(nodes), len(order), nodes_at, nodes_at + NODE.size * len(nodes)
        )
    )
    for node in nodes:
        out += NODE.pack(*node)
    for s in order:
        out += THING.pack(s.ref, s.model)
    return bytes(out)


def unpack_tree(data: bytes, offset: int) -> dict:
    """Reads one back (for tests and reports): the leaves' boxes in the
    world, with the (object, model) pairs in each, and the nodes."""
    *center, scale, node_count, thing_count, nodes_at, things_at = TREE.unpack_from(data, offset)
    nodes = [NODE.unpack_from(data, nodes_at + NODE.size * i) for i in range(node_count)]
    things = [THING.unpack_from(data, things_at + THING.size * i) for i in range(thing_count)]

    def world(steps) -> Vector:
        return tuple(center[k] + scale * steps[k] for k in range(3))

    leaves = [(world(n[0:3]), world(n[3:6]), things[n[6] : n[6] + n[7]]) for n in nodes if n[7]]
    return {"center": center, "scale": scale, "nodes": nodes, "things": things, "leaves": leaves}

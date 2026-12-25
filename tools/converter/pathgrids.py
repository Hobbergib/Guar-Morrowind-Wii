"""Path grids (PGRD): the points and links a cell's actors walk along.

OpenMW finds ways over a navigation mesh it builds from the scene, with the
game's path grids as its fallback ([Navigator] enable = false). The Wii uses
the grids (docs/soul.md), so what's written here is what OpenMW's
PathgridGraph (apps/openmw/mwmechanics/pathgrid.cpp) has: each point with the
points it leads to, and which part of the grid it's in: two points are in the
same part when each can be reached from the other, so an actor never sets out
for somewhere it can't get to.

Coordinates stay as the game has them: a cell's own, counted from its corner
outside.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass

MAX_POINTS = 0xFFFF
GRID = struct.Struct(">HHI")  # points, reserved, links: 8 bytes
POINT = struct.Struct(">3iHHBxxx")  # x y z, its first link, its part, its links: 20 bytes


@dataclass
class PathGrid:
    points: list[tuple[int, int, int]]
    links: list[list[int]]  # the points each leads to, in the file's order
    parts: list[int]


def grid_of(rec) -> PathGrid | None:
    """ESM::Pathgrid::load; None for one without points (nothing to walk
    on), or damaged."""
    pgrp, pgrc = rec.first("PGRP"), rec.first("PGRC")
    if pgrp is None or not pgrp.data or len(pgrp.data) % 16:
        return None
    raw = [struct.unpack_from("<3iBB", pgrp.data, at) for at in range(0, len(pgrp.data), 16)]
    if len(raw) > MAX_POINTS:
        return None
    targets = list(struct.unpack(f"<{len(pgrc.data) // 4}I", pgrc.data)) if pgrc is not None else []
    links, at = [], 0
    for *_xyz, _auto, count in raw:
        links.append(targets[at : at + count])
        at += count
    if at > len(targets) or any(t >= len(raw) for link in links for t in link):
        return None
    return PathGrid([r[:3] for r in raw], links, connected_parts(links))


def connected_parts(links: list[list[int]]) -> list[int]:
    """Which part each point is in: the strongly connected components
    (OpenMW's by Tarjan's algorithm; here Tarjan's too, without recursion,
    which a long path would run out of)."""
    count = len(links)
    index = [-1] * count
    low = [0] * count
    part = [-1] * count
    stack: list[int] = []
    found = parts = 0
    for root in range(count):
        if index[root] >= 0:
            continue
        work = [(root, 0)]
        while work:
            v, at = work.pop()
            if at == 0:
                index[v] = low[v] = found
                found += 1
                stack.append(v)
            else:
                low[v] = min(low[v], low[links[v][at - 1]])
            for k in range(at, len(links[v])):
                w = links[v][k]
                if index[w] < 0:
                    work.append((v, k + 1))
                    work.append((w, 0))
                    break
                if part[w] < 0:
                    low[v] = min(low[v], index[w])
            else:
                if low[v] == index[v]:
                    while True:
                        w = stack.pop()
                        part[w] = parts
                        if w == v:
                            break
                    parts += 1
    return part


def grids(world) -> dict[tuple, PathGrid]:
    """Every cell's grid, by the cell's place in world.cells ("ext", x, y) or
    ("int", name)."""
    out = {}
    for key, (rec, _source) in world.records.items():
        if key[0] != "PGRD" or rec.deleted:
            continue
        grid = grid_of(rec)
        if grid is not None:
            out[key[1:]] = grid
    return out


def pack_grid(grid: PathGrid) -> bytes:
    """The grid as a cell file has it: the points, then every point's links
    in a row (u16 each)."""
    points, flat = bytearray(), []
    for xyz, links, part in zip(grid.points, grid.links, grid.parts):
        points += POINT.pack(*xyz, len(flat), part, len(links))
        flat += links
    out = GRID.pack(len(grid.points), 0, len(flat)) + bytes(points)
    out += struct.pack(f">{len(flat)}H", *flat)
    return out + bytes(-len(out) % 4)


def unpack_grid(data: bytes, at: int) -> PathGrid:
    """Back, for tests and reports."""
    count, _, link_count = GRID.unpack_from(data, at)
    at += GRID.size
    raw = [POINT.unpack_from(data, at + POINT.size * i) for i in range(count)]
    flat = struct.unpack_from(f">{link_count}H", data, at + POINT.size * count)
    return PathGrid(
        [r[:3] for r in raw], [list(flat[r[3] : r[3] + r[5]]) for r in raw], [r[4] for r in raw]
    )

"""Terrain for the pack: each exterior cell's land, compact
(.gtr files, docs/formats.md).

A LAND record is a 65 x 65 grid of vertices, 128 units apart, covering one
8192-unit cell: heights, normals, vertex colors, and a 16 x 16 grid of
texture indices (one per 4 x 4 quads). The converter decodes it as OpenMW
does (components/esm3/loadland.cpp, components/esmterrain/storage.cpp):

* Heights: a starting offset and a byte of difference per vertex, row by
  row, times 8. They're stored as height / 8 in 16 bits.
* Normals and colors: the last row and column take the next cell's first
  ("normals apparently don't connect seamlessly between cells"), and corner
  normals are the average of their four neighbors. Normals are rescaled to
  64 = 1.0, as GX reads 8-bit normals.
* Textures: VTEX is stored in 4 x 4 blocks and is transposed; an index of 0
  is the default texture, otherwise it names the LTEX with index - 1 in the
  plugin that made the LAND record. OpenMW nudges the texture grid to look
  like the original game: a texture cell covers quads 4r + 1 to 4r + 4 in X
  and 4c - 1 to 4c + 2 in Y, so the converter writes the texture of every
  quad, plus a ring of one quad from the neighboring cells, and the Wii
  blends them per vertex (a vertex weighs the four quads around it). That
  gives a blend two quads wide at texture boundaries, like OpenMW's
  linearly filtered blend map.

The Wii builds the mesh itself: it's a regular grid, so storing the land
compactly (about 38 KB a cell) beats storing display lists (about 200 KB).
"""

from __future__ import annotations

import math
import struct
from dataclasses import dataclass, field
from typing import Callable

LAND_SIZE = 65
QUADS = LAND_SIZE - 1
CELL_SIZE = 8192
HEIGHT_SCALE = 8
TEXTURE_CELLS = 16
RING = QUADS + 2  # quads -1 to 64, with the neighbors' edges

DEFAULT_TEXTURE = "_land_default.dds"

GTR_MAGIC = b"GTER"
GTR_VERSION = 1
# magic, version, flags, x, y, texture count, reserved, offsets of heights,
# normals, colors, quad textures, names, then the lowest and highest height.
GTR_HEADER = struct.Struct(">4sHHiiHHIIIIIff16x")  # 64 bytes
GTR_FLAG_COLORS = 0x0001


@dataclass
class Land:
    heights: list[float]  # 65 x 65, row by row (y, then x)
    normals: list[tuple[int, int, int]] | None
    colors: list[tuple[int, int, int]] | None
    textures: list[int] | None  # 16 x 16 VTEX values, transposed (y, then x)
    plugin: int  # load order index of the file that made it


@dataclass
class TerrainFile:
    x: int
    y: int
    pack_name: str
    textures: list[str] = field(default_factory=list)  # pack names
    data: bytes = b""


def decode_land(rec, plugin: int) -> Land | None:
    """A LAND record's grids, as OpenMW's loadLandRecordData; None without
    heights."""
    vhgt = rec.first("VHGT")
    if vhgt is None or len(vhgt.data) < 4 + LAND_SIZE * LAND_SIZE:
        return None
    offset = struct.unpack_from("<f", vhgt.data)[0]
    deltas = struct.unpack_from(f"<{LAND_SIZE * LAND_SIZE}b", vhgt.data, 4)
    heights = [0.0] * (LAND_SIZE * LAND_SIZE)
    row_offset = offset
    for y in range(LAND_SIZE):
        row_offset += deltas[y * LAND_SIZE]
        heights[y * LAND_SIZE] = row_offset * HEIGHT_SCALE
        col = row_offset
        for x in range(1, LAND_SIZE):
            col += deltas[y * LAND_SIZE + x]
            heights[y * LAND_SIZE + x] = col * HEIGHT_SCALE

    normals = colors = textures = None
    vnml = rec.first("VNML")
    if vnml is not None and len(vnml.data) >= 3 * LAND_SIZE * LAND_SIZE:
        raw = struct.unpack_from(f"<{3 * LAND_SIZE * LAND_SIZE}b", vnml.data)
        normals = [tuple(raw[3 * i : 3 * i + 3]) for i in range(LAND_SIZE * LAND_SIZE)]
    vclr = rec.first("VCLR")
    if vclr is not None and len(vclr.data) >= 3 * LAND_SIZE * LAND_SIZE:
        raw = vclr.data
        colors = [tuple(raw[3 * i : 3 * i + 3]) for i in range(LAND_SIZE * LAND_SIZE)]
    vtex = rec.first("VTEX")
    if vtex is not None and len(vtex.data) >= 2 * TEXTURE_CELLS * TEXTURE_CELLS:
        raw = struct.unpack_from(f"<{TEXTURE_CELLS * TEXTURE_CELLS}H", vtex.data)
        textures = [0] * (TEXTURE_CELLS * TEXTURE_CELLS)
        read = 0
        for y1 in range(4):
            for x1 in range(4):
                for y2 in range(4):
                    for x2 in range(4):
                        textures[(y1 * 4 + y2) * 16 + (x1 * 4 + x2)] = raw[read]
                        read += 1
    return Land(heights, normals, colors, textures, plugin)


def land_textures(content_files) -> list[dict[int, str]]:
    """Per content file (load order), LTEX index -> texture file name."""
    out = []
    for cf in content_files:
        by_index = {}
        for rec in cf.records:
            if rec.type != "LTEX" or rec.deleted:
                continue
            index, name = rec.first("INTV"), rec.string("DATA")
            if index is not None and len(index.data) >= 4 and name:
                by_index[struct.unpack_from("<I", index.data)[0]] = name
        out.append(by_index)
    return out


def _normalized(n) -> tuple[int, int, int]:
    length = math.sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2])
    if length < 1e-6:
        return (0, 0, 64)
    return tuple(max(-64, min(64, round(c / length * 64))) for c in n)


class _World:
    """The decoded land of every exterior cell, and lookups across edges."""

    def __init__(self, lands: dict[tuple[int, int], Land]):
        self.lands = lands

    @staticmethod
    def _wrap(cx: int, cy: int, vx: int, vy: int) -> tuple[int, int, int, int]:
        """Like OpenMW's fixNormal: a vertex on or past the far edge is the
        next cell's (the last row and column repeat the next cell's first)."""
        while vx >= QUADS:
            cx, vx = cx + 1, vx - QUADS
        while vx < 0:
            cx, vx = cx - 1, vx + QUADS
        while vy >= QUADS:
            cy, vy = cy + 1, vy - QUADS
        while vy < 0:
            cy, vy = cy - 1, vy + QUADS
        return cx, cy, vx, vy

    def _unit_normals(self, land: Land) -> list[tuple[float, float, float]]:
        if not hasattr(land, "unit"):
            unit = []
            for n in land.normals:
                length = math.sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) or 1.0
                unit.append((n[0] / length, n[1] / length, n[2] / length))
            land.unit = unit
            land.quantized = [_normalized(n) for n in unit]
        return land.unit

    def raw_normal(self, cx, cy, vx, vy):
        land = self.lands.get((cx, cy))
        if land is None or land.normals is None:
            return None
        return self._unit_normals(land)[vy * LAND_SIZE + vx]

    def normal(self, cx: int, cy: int, vx: int, vy: int) -> tuple[int, int, int]:
        land = self.lands.get((cx, cy))
        edge = vx in (0, QUADS) or vy in (0, QUADS)
        if not edge and land is not None and land.normals is not None:
            self._unit_normals(land)
            return land.quantized[vy * LAND_SIZE + vx]
        own = self.raw_normal(cx, cy, vx, vy) or (0.0, 0.0, 1.0)
        n = own
        if vx == QUADS or vy == QUADS:
            n = self.raw_normal(*self._wrap(cx, cy, vx, vy)) or own
        if vx in (0, QUADS) and vy in (0, QUADS):  # corners: average the four around
            total = [0.0, 0.0, 0.0]
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                m = self.raw_normal(*self._wrap(cx, cy, vx + dx, vy + dy)) or n
                total = [total[k] + m[k] for k in range(3)]
            n = tuple(total)
        return _normalized(n)

    def color(self, cx: int, cy: int, vx: int, vy: int) -> tuple[int, int, int]:
        land = self.lands[(cx, cy)]
        if vx == QUADS or vy == QUADS:
            nx, ny, wx, wy = cx + (vx == QUADS), cy + (vy == QUADS), vx % QUADS, vy % QUADS
            other = self.lands.get((nx, ny))
            if other is not None and other.colors is not None:
                return other.colors[wy * LAND_SIZE + wx]
        if land.colors is None:
            return (255, 255, 255)
        return land.colors[vy * LAND_SIZE + vx]

    def texture_at(self, cx: int, cy: int, qx: int, qy: int) -> tuple[int, int]:
        """(VTEX value, plugin) of the texture covering quad (qx, qy), which
        may be in the ring around the cell."""
        r, c = (qx - 1) // 4, (qy + 1) // 4  # OpenMW's nudge, in quads
        tcx, tcy = cx + r // TEXTURE_CELLS, cy + c // TEXTURE_CELLS
        land = self.lands.get((tcx, tcy))
        if land is None or land.textures is None:
            return (0, 0)
        return (land.textures[(c % TEXTURE_CELLS) * TEXTURE_CELLS + r % TEXTURE_CELLS], land.plugin)


def build_terrain(
    world, content_files, texture_path: Callable[[str], str | None]
) -> list[TerrainFile]:
    """Every exterior cell with land. texture_path(name from LTEX) -> the
    texture's pack name, or None if the game doesn't have it."""
    lands = {}
    for key, (rec, source) in world.records.items():
        if key[0] == "LAND" and len(key) == 3:
            land = decode_land(rec, source)
            if land is not None:
                lands[(key[1], key[2])] = land
    ltex = land_textures(content_files)
    w = _World(lands)
    names: dict[tuple[int, int], str | None] = {}

    def texture_name(vtex: int, plugin: int) -> str | None:
        key = (vtex, plugin)
        if key not in names:
            file = DEFAULT_TEXTURE
            if vtex != 0:
                file = ltex[plugin].get(vtex - 1, DEFAULT_TEXTURE) if plugin < len(ltex) else file
            names[key] = texture_path(file) or texture_path(DEFAULT_TEXTURE)
        return names[key]

    out = []
    for (cx, cy), land in sorted(lands.items()):
        tf = TerrainFile(cx, cy, f"terrain/{cx},{cy}.gtr")
        quad_textures = bytearray(RING * RING)
        index: dict[str | None, int] = {}
        for qy in range(-1, QUADS + 1):
            for qx in range(-1, QUADS + 1):
                name = texture_name(*w.texture_at(cx, cy, qx, qy))
                if name not in index:
                    if len(index) == 255:
                        raise ValueError(f"terrain {cx},{cy}: more than 255 textures")
                    index[name] = len(index)
                    tf.textures.append(name or "")
                quad_textures[(qy + 1) * RING + qx + 1] = index[name]
        tf.data = write_gtr(cx, cy, land, w, quad_textures, tf.textures)
        out.append(tf)
    return out


def _pad32(data: bytearray) -> None:
    data.extend(bytes(-len(data) % 32))


def write_gtr(cx, cy, land: Land, w: _World, quad_textures: bytes, textures: list[str]) -> bytes:
    body = bytearray(GTR_HEADER.size)
    heights_offset = len(body)
    stored = [max(-32768, min(32767, round(h / HEIGHT_SCALE))) for h in land.heights]
    body += struct.pack(f">{len(stored)}h", *stored)
    _pad32(body)
    normals_offset = len(body)
    normals = [
        c for vy in range(LAND_SIZE) for vx in range(LAND_SIZE) for c in w.normal(cx, cy, vx, vy)
    ]
    body += struct.pack(f">{len(normals)}b", *normals)
    _pad32(body)
    colors_offset = 0
    flags = 0
    if land.colors is not None:
        colors_offset = len(body)
        flags |= GTR_FLAG_COLORS
        for vy in range(LAND_SIZE):
            for vx in range(LAND_SIZE):
                body += bytes(w.color(cx, cy, vx, vy))
        _pad32(body)
    quads_offset = len(body)
    body += quad_textures
    _pad32(body)
    names_offset = len(body)
    for name in textures:
        encoded = name.encode("latin-1")
        body += bytes([len(encoded)]) + encoded
    _pad32(body)
    GTR_HEADER.pack_into(
        body,
        0,
        GTR_MAGIC,
        GTR_VERSION,
        flags,
        cx,
        cy,
        len(textures),
        0,
        heights_offset,
        normals_offset,
        colors_offset,
        quads_offset,
        names_offset,
        min(land.heights),
        max(land.heights),
    )
    return bytes(body)


def gtr_textures(data: bytes) -> list[str]:
    """A .gtr file's ground texture names (pack names; "" where the game
    had no file)."""
    f = GTR_HEADER.unpack_from(data)
    if f[0] != GTR_MAGIC:
        raise ValueError("not a .gtr file")
    count, names_off = f[5], f[11]
    names, pos = [], names_off
    for _ in range(count):
        n = data[pos]
        names.append(data[pos + 1 : pos + 1 + n].decode("latin-1"))
        pos += 1 + n
    return names


def read_gtr(data: bytes) -> dict:
    """Reads a .gtr file back (for tests)."""
    f = GTR_HEADER.unpack_from(data)
    if f[0] != GTR_MAGIC:
        raise ValueError("not a .gtr file")
    _, version, flags, cx, cy, count, _, h_off, n_off, c_off, q_off, names_off, lo, hi = f
    heights = struct.unpack_from(f">{LAND_SIZE * LAND_SIZE}h", data, h_off)
    normals = struct.unpack_from(f">{3 * LAND_SIZE * LAND_SIZE}b", data, n_off)
    colors = data[c_off : c_off + 3 * LAND_SIZE * LAND_SIZE] if flags & GTR_FLAG_COLORS else None
    quads = data[q_off : q_off + RING * RING]
    names, pos = [], names_off
    for _ in range(count):
        n = data[pos]
        names.append(data[pos + 1 : pos + 1 + n].decode("latin-1"))
        pos += 1 + n
    return {
        "version": version,
        "x": cx,
        "y": cy,
        "heights": heights,
        "normals": [normals[3 * i : 3 * i + 3] for i in range(LAND_SIZE * LAND_SIZE)],
        "colors": colors,
        "quads": quads,
        "textures": names,
        "range": (lo, hi),
    }

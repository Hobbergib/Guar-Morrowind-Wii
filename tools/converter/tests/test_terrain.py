"""Tests for terrain (.gtr files)."""

import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import terrain  # noqa: E402
from esm import ContentFile, Header, Record, write_content_file, zstring  # noqa: E402
from loadorder import merge  # noqa: E402
from test_loadorder import sub  # noqa: E402

N = terrain.LAND_SIZE


def land(x, y, offset=0.0, deltas=None, normals=None, colors=None, vtex=None):
    """A LAND record. vtex: 16 x 16 values in grid order (y, then x),
    stored in the file's 4 x 4 block order."""
    subs = [sub("INTV", struct.pack("<ii", x, y)), sub("DATA", struct.pack("<I", 9))]
    if normals is not None:
        subs.append(sub("VNML", bytes(b & 0xFF for n in normals for b in n)))
    deltas = deltas or [0] * (N * N)
    subs.append(
        sub("VHGT", struct.pack("<f", offset) + struct.pack(f"<{N * N}b", *deltas) + bytes(3))
    )
    if colors is not None:
        subs.append(sub("VCLR", bytes(c for rgb in colors for c in rgb)))
    if vtex is not None:
        raw = []
        for y1 in range(4):
            for x1 in range(4):
                for y2 in range(4):
                    for x2 in range(4):
                        raw.append(vtex[(y1 * 4 + y2) * 16 + x1 * 4 + x2])
        subs.append(sub("VTEX", struct.pack("<256H", *raw)))
    return Record("LAND", 0, subs)


def ltex(name, index, texture):
    return Record(
        "LTEX",
        0,
        [
            sub("NAME", zstring(name)),
            sub("INTV", struct.pack("<I", index)),
            sub("DATA", zstring(texture)),
        ],
    )


class DecodeTest(unittest.TestCase):
    def test_heights_accumulate_by_row(self):
        deltas = [0] * (N * N)
        deltas[0] = 2  # first vertex: offset + 2
        deltas[1] = 1  # along the row
        deltas[N] = -1  # next row starts from the row above's first
        decoded = terrain.decode_land(land(0, 0, offset=10.0, deltas=deltas), 0)
        self.assertEqual(decoded.heights[0], 12 * 8)
        self.assertEqual(decoded.heights[1], 13 * 8)
        self.assertEqual(decoded.heights[2], 13 * 8)
        self.assertEqual(decoded.heights[N], 11 * 8)

    def test_vtex_transposed(self):
        grid = list(range(256))
        decoded = terrain.decode_land(land(0, 0, vtex=grid), 0)
        self.assertEqual(decoded.textures, grid)

    def test_no_heights_no_land(self):
        self.assertIsNone(terrain.decode_land(Record("LAND", 0, [sub("INTV", bytes(8))]), 0))


class WorldTest(unittest.TestCase):
    def world(self, lands):
        return terrain._World({k: terrain.decode_land(v, 0) for k, v in lands.items()})

    def test_texture_grid_nudged_like_openmw(self):
        grid = [0] * 256
        grid[0 * 16 + 0] = 5  # texture cell (0, 0)
        grid[1 * 16 + 0] = 6  # (0, 1)
        grid[0 * 16 + 1] = 7  # (1, 0)
        w = self.world({(0, 0): land(0, 0, vtex=grid)})
        # Texture cell 0 covers quads 1-4 in X and 0-2 (from -1) in Y.
        self.assertEqual(w.texture_at(0, 0, 1, 0), (5, 0))
        self.assertEqual(w.texture_at(0, 0, 4, 2), (5, 0))
        self.assertEqual(w.texture_at(0, 0, 5, 0), (7, 0))
        self.assertEqual(w.texture_at(0, 0, 1, 3), (6, 0))
        # Quad 0 in X belongs to the cell to the west: none here, so default.
        self.assertEqual(w.texture_at(0, 0, 0, 0), (0, 0))

    def test_texture_from_the_neighbor(self):
        west = [0] * 256
        west[0 * 16 + 15] = 9  # its last texture cell in X
        w = self.world({(0, 0): land(0, 0, vtex=[1] * 256), (-1, 0): land(-1, 0, vtex=west)})
        self.assertEqual(w.texture_at(0, 0, 0, 0), (9, 0))
        self.assertEqual(w.texture_at(0, 0, -1, 0), (9, 0))

    def test_edge_normals_from_the_next_cell(self):
        flat = [(0, 0, 127)] * (N * N)
        tilted = [(127, 0, 0)] * (N * N)
        w = self.world({(0, 0): land(0, 0, normals=flat), (1, 0): land(1, 0, normals=tilted)})
        self.assertEqual(w.normal(0, 0, 10, 10), (0, 0, 64))  # rescaled to 64
        self.assertEqual(w.normal(0, 0, 64, 10), (64, 0, 0))  # the next cell's first column
        # Without a neighbor, the cell's own normal stays.
        self.assertEqual(w.normal(1, 0, 64, 10), (64, 0, 0))

    def test_edge_colors_from_the_next_cell(self):
        red = [(255, 0, 0)] * (N * N)
        blue = [(0, 0, 255)] * (N * N)
        w = self.world({(0, 0): land(0, 0, colors=red), (0, 1): land(0, 1, colors=blue)})
        self.assertEqual(w.color(0, 0, 3, 3), (255, 0, 0))
        self.assertEqual(w.color(0, 0, 3, 64), (0, 0, 255))


class BuildTest(unittest.TestCase):
    def test_build_and_read_back(self):
        grid = [1] * 256
        grid[5 * 16 + 5] = 2
        records = [
            ltex("grass", 0, "tx_grass.tga"),
            ltex("rock", 1, "tx_rock.tga"),
            land(-2, -9, offset=4.0, colors=[(10, 20, 30)] * (N * N), vtex=grid),
        ]
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "Morrowind.esm"
            write_content_file(path, Header(), records)
            files = [ContentFile.load(path)]
            world = merge(files)
        paths = {"tx_grass.tga": "textures/tx_grass.gtx", "tx_rock.tga": "textures/tx_rock.gtx"}
        built = terrain.build_terrain(world, files, lambda name: paths.get(name))
        (cell,) = built
        self.assertEqual(cell.pack_name, "terrain/-2,-9.gtr")
        # No default texture in the game here, so the ring's missing neighbors have none.
        self.assertEqual(set(cell.textures), {"textures/tx_grass.gtx", "textures/tx_rock.gtx", ""})

        back = terrain.read_gtr(cell.data)
        self.assertEqual((back["x"], back["y"]), (-2, -9))
        self.assertEqual(back["heights"][0], 4)  # height / 8
        self.assertEqual(back["colors"][:3], bytes((10, 20, 30)))
        self.assertEqual(back["normals"][0], (0, 0, 64))  # no VNML: straight up
        rock = back["textures"].index("textures/tx_rock.gtx")
        # Texture cell (5, 5): quads 21-24 in X, 19-22 in Y; ring index adds 1.
        self.assertEqual(back["quads"][(19 + 1) * terrain.RING + 21 + 1], rock)
        self.assertNotEqual(back["quads"][(19 + 1) * terrain.RING + 20 + 1], rock)


if __name__ == "__main__":
    unittest.main()

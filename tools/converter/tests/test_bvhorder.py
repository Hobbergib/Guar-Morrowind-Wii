"""Tests for the order Bullet meets a mesh's triangles in (bvhorder.py),
against what Bullet 3.24 (double precision) answered for the same meshes
(btBvhTriangleMeshShape::processAllTriangles over everything)."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import bvhorder  # noqa: E402


def grid(n):
    """A level floor of n x n squares: the middles land on the splits."""
    out = []
    for i in range(n):
        for j in range(n):
            x, y = 32.0 * i, 32.0 * j
            a, b = (x, y, 0.0), (x + 32, y, 0.0)
            c, d = (x + 32, y + 32, 0.0), (x, y + 32, 0.0)
            out += [(a, b, c), (a, c, d)]
    return out


def heap(n):
    """Triangles anywhere, the same each time."""
    seed = 7

    def step():
        nonlocal seed
        seed = (seed * 1103515245 + 12345) & 0x7FFFFFFF
        return (seed >> 8) % 400 / 4.0

    return [tuple((step(), step(), step()) for _ in range(3)) for _ in range(n)]


BULLET_GRID = [
    30,
    31,
    28,
    29,
    22,
    23,
    20,
    21,
    26,
    27,
    18,
    19,
    24,
    25,
    16,
    17,
    14,
    15,
    12,
    13,
    6,
    7,
    4,
    5,
    10,
    11,
    8,
    9,
    2,
    3,
    0,
    1,
]
BULLET_HEAP = [
    15,
    5,
    6,
    12,
    16,
    24,
    27,
    32,
    18,
    23,
    26,
    9,
    39,
    37,
    3,
    38,
    35,
    13,
    0,
    29,
    31,
    7,
    14,
    1,
    28,
    8,
    36,
    17,
    34,
    2,
    25,
    20,
    10,
    4,
    11,
    22,
    30,
    21,
    19,
    33,
]


class OrderTest(unittest.TestCase):
    def test_as_bullet(self):
        self.assertEqual(bvhorder.leaves(bvhorder.bullet_tree(grid(4))), BULLET_GRID)
        self.assertEqual(bvhorder.leaves(bvhorder.bullet_tree(heap(40))), BULLET_HEAP)

    def test_small(self):
        self.assertIsNone(bvhorder.bullet_tree([]))
        self.assertEqual(bvhorder.bullet_tree(grid(1)[:1]), 0)
        same = [grid(1)[0]] * 5  # all in one place: halved, none left out
        self.assertEqual(sorted(bvhorder.leaves(bvhorder.bullet_tree(same))), [0, 1, 2, 3, 4])

    def test_renumber(self):
        tree = ((0, 1), (2, (3, 4)))
        self.assertEqual(bvhorder.renumber(tree, lambda i: i + 10), ((10, 11), (12, (13, 14))))
        kept = {1: 0, 3: 1, 4: 2}
        self.assertEqual(bvhorder.renumber(tree, kept.get), (0, (1, 2)))
        self.assertIsNone(bvhorder.renumber(tree, {}.get))


if __name__ == "__main__":
    unittest.main()

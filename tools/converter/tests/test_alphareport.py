"""Tests for budget --cell --alpha (alphareport.py)."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import alphareport  # noqa: E402
from mesh import RENDER_NO_DEPTH_WRITE, RENDER_TWO_SIDED  # noqa: E402

GREATER = 4


class AlphaReportTest(unittest.TestCase):
    def test_passes(self):
        self.assertTrue(alphareport.passes(GREATER, 200, 133))
        self.assertFalse(alphareport.passes(GREATER, 133, 133))
        self.assertTrue(alphareport.passes(0, 0, 255))  # ALWAYS
        self.assertFalse(alphareport.passes(7, 255, 0))  # NEVER

    def test_level_stats(self):
        # Two texels: white and solid, black and clear.
        rgba = bytes([255, 255, 255, 255, 0, 0, 0, 0])
        shown, bright = alphareport.level_stats(rgba, GREATER, 128)
        self.assertAlmostEqual(shown, 0.5)
        self.assertAlmostEqual(bright, 1.0, places=3)
        # Blended: weighted by alpha.
        shown, bright = alphareport.level_stats(bytes([255, 255, 255, 51]), None, 0)
        self.assertAlmostEqual(shown, 0.2)
        self.assertAlmostEqual(bright, 1.0, places=3)
        self.assertEqual(alphareport.level_stats(bytes([9, 9, 9, 0]), GREATER, 128), (0.0, 0.0))

    def test_describe(self):
        # Blending SRC_ALPHA/INV_SRC_ALPHA, test GREATER 133: foliage.
        flags = 0x0001 | (6 << 1) | (7 << 5) | 0x0200 | (GREATER << 10)
        settings, how = alphareport.describe(flags, 133, RENDER_TWO_SIDED)
        self.assertEqual(settings, "blend SRC_ALPHA/INV_SRC_ALPHA, test GREATER 133, two-sided")
        self.assertIn("solid pass, tested", how)
        settings, how = alphareport.describe(0x0001 | (6 << 1) | (7 << 5), 0, RENDER_NO_DEPTH_WRITE)
        self.assertEqual(how, "late pass, blended, no depth writes")


if __name__ == "__main__":
    unittest.main()

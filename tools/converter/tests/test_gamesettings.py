"""pack/gmst.bin (gamesettings.py)."""

import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import gamesettings as g  # noqa: E402
from esm import Record, Subrecord, zstring  # noqa: E402
from farrefs import name_hash  # noqa: E402
from loadorder import MergedWorld  # noqa: E402


def world(**values):
    w = MergedWorld()
    for name, value in values.items():
        subs = [Subrecord("NAME", zstring(name))]
        if isinstance(value, str):
            subs.append(Subrecord("STRV", value.encode("cp1252")))
        elif value is not None:
            tag, form = ("FLTV", "<f") if isinstance(value, float) else ("INTV", "<i")
            subs.append(Subrecord(tag, struct.pack(form, value)))
        w.records[("GMST", name.lower())] = (Record("GMST", 0, subs), 0)
    return w


class GameSettingsTests(unittest.TestCase):
    def test_another_code_page(self):
        w = world(sOne="")
        rec, _file = w.records[("GMST", "sone")]
        rec.first("STRV").data = b"Chu\x9d"  # Windows-1250's t with caron: not in 1252
        self.assertIn(b"Chu?\0", g.settings(w))

    def test_every_kind(self):
        data = g.settings(
            world(
                sGoodbye="Goodbye", iMax=-3, fMult=0.5, sNone=None, sBye="Goodbye", sDash="\u2013"
            )
        )
        magic, version, _zero, count, size = g.HEADER.unpack_from(data)
        self.assertEqual((magic, version, count), (b"GGMS", 1, 6))
        text = data[g.HEADER.size + g.ENTRY.size * count :]
        self.assertEqual((len(text), len(data) % 4), (size, 0))
        found = {}
        keys = []
        for i in range(count):
            key, kind, raw = g.ENTRY.unpack_from(data, g.HEADER.size + g.ENTRY.size * i)
            keys.append(key)
            if chr(kind) == "s":
                (at,) = struct.unpack(">I", raw)
                value = text[at : text.index(b"\0", at)].decode("cp1252")
            else:
                (value,) = struct.unpack(">i" if chr(kind) == "i" else ">f", raw)
            found[key] = value
        self.assertEqual(keys, sorted(keys))
        self.assertEqual(
            [found[name_hash(n)] for n in ("sgoodbye", "IMAX", "fMult", "sNone", "sDash")],
            ["Goodbye", -3, 0.5, "", "\u2013"],
        )
        self.assertEqual(text.count(b"Goodbye"), 1)  # the same text once

    def test_none(self):
        self.assertEqual(g.settings(MergedWorld())[4:16], struct.pack(">HHII", 1, 0, 0, 4))


if __name__ == "__main__":
    unittest.main()

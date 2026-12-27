"""Tests for the pack's items (items.py). What OpenMW makes of the same
records, and the engine of this file, is tools/itemref's to compare."""

import random
import struct
import sys
import unittest
from collections import namedtuple
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import items  # noqa: E402
from actorstats import MOST_PICKS, carried  # noqa: E402
from esm import zstring  # noqa: E402
from farrefs import name_hash as script_hash  # noqa: E402
from test_actors import world  # noqa: E402
from test_cells import interior_with_light, placed  # noqa: E402
from test_loadorder import named, sub  # noqa: E402
from test_npcs import armor, clothing, levelled, npc  # noqa: E402

Item = namedtuple("Item", "name spelled weight value script kept_as kind")
Holder = namedtuple("Holder", "kind flags entries")
FILE_KINDS = (
    "potion apparatus armor book clothing ingredient light lockpick misc probe repair weapon"
)


def game_hash(item_id):
    """What core/pack.c's pack_hash makes of an ID in a script or a cell."""
    h = 0xCBF29CE484222325
    for byte in item_id.encode("cp1252").replace(b"\\", b"/").lstrip(b"/"):
        h = ((h ^ (byte + 32 if 65 <= byte <= 90 else byte)) * 0x100000001B3) % 2**64
    return h


def record(kind, item_id, tag, data, name="", script=""):
    subs = [sub(tag, data)]
    if name:
        subs.append(sub("FNAM", zstring(name)))
    if script:
        subs.append(sub("SCRI", zstring(script)))
    return named(kind, item_id, *subs)


def misc(item_id, weight=1.0, value=1, **more):
    return record("MISC", item_id, "MCDT", struct.pack("<fii", weight, value, 0), **more)


def holds(kind, holder_id, *things):
    subs = [
        sub("NPCO", struct.pack("<i", count) + name.encode("cp1252").ljust(32, b"\0"))
        for name, count in things
    ]
    return named(kind, holder_id, *subs)


class File:
    """pack/items.bin read as docs/formats.md has it, its numbers turned back
    into IDs (of these, in lowercase)."""

    def __init__(self, data, *ids):
        magic, version, zero = struct.unpack_from(">4sHH", data)
        assert (magic, version, zero) == (b"GITM", 1, 0)
        at = [struct.unpack_from(">II", data, 8 + 8 * i) for i in range(6)]
        assert all(offset % 8 == 0 for offset, _count in at)
        self.offsets, self.text_at = at, at[5][0]
        assert self.text_at + at[5][1] == len(data)
        self.data = data
        known = {game_hash(i): i.lower() for i in ids}

        def rows(section, form):
            offset, count = at[section]
            size = struct.calcsize(form)
            return [struct.unpack_from(form, data, offset + i * size) for i in range(count)]

        raw, lists = rows(0, ">QIIfiIHBB"), rows(1, ">QIHBB")
        hashes = [r[0] for r in raw] + [r[0] for r in lists]
        self.sorted = [r[0] for r in raw] == sorted(r[0] for r in raw)
        self.sorted &= [r[0] for r in lists] == sorted(r[0] for r in lists)

        def name(number):
            return known[hashes[number]] if number != 0xFFFF else None

        kinds = FILE_KINDS.split()
        self.items = {
            known[r[0]]: Item(
                self.words(r[1]), self.words(r[2]), r[3], r[4], r[5], name(r[6]), kinds[r[7]]
            )
            for r in raw
        }
        entries, held = rows(2, ">HH"), rows(4, ">Hh")
        self.lists = {
            known[h]: (chance, flags, [(name(w), lev) for w, lev in entries[first : first + n]])
            for h, first, n, chance, flags in lists
        }
        holders = rows(3, ">QIHBB")
        self.sorted &= [r[0] for r in holders] == sorted(r[0] for r in holders)
        self.holders = {
            known[h]: Holder(kind, flags, [(name(w), c) for w, c in held[first : first + n]])
            for h, first, n, kind, flags in holders
        }

    def words(self, offset):
        start = self.text_at + offset
        return self.data[start : self.data.index(b"\0", start)].decode("cp1252")


def file_of(*records):
    w = world(*records)
    data, report = items.build(w)
    ids = [rec.string("NAME") or "" for rec, _file in w.records.values()]
    return File(data, *ids), report, w


class ItemsTest(unittest.TestCase):
    def test_every_kind_with_its_weight_and_value(self):
        numbers = struct.pack("<fi", 2.5, 40)
        blank = bytes(8)
        f, report, _w = file_of(
            record("ALCH", "p", "ALDT", numbers + bytes(4)),
            record("APPA", "a", "AADT", struct.pack("<iffi", 1, 0.5, 2.5, 40)),
            armor("helmet", 0, 10, weight=2.5, value=40),
            record("BOOK", "b", "BKDT", numbers + bytes(12)),
            record("CLOT", "c", "CTDT", struct.pack("<ifHH", 2, 2.5, 40, 0xFFFF)),
            record("INGR", "i", "IRDT", numbers + bytes(48)),
            record("LIGH", "l", "LHDT", numbers + bytes(16)),
            record("LOCK", "k", "LKDT", numbers + blank),
            misc("m", 2.5, 40),
            record("PROB", "o", "PBDT", numbers + blank),
            record("REPA", "r", "RIDT", numbers + blank),
            record("WEAP", "w", "WPDT", numbers + bytes(24)),
            named("STAT", "barrel"),
        )
        self.assertEqual({i.kind for i in f.items.values()}, set(FILE_KINDS.split()))
        self.assertEqual({(i.weight, i.value) for i in f.items.values()}, {(2.5, 40)})
        self.assertEqual((f.items["helmet"].kind, f.items["i"].kind), ("armor", "ingredient"))
        self.assertTrue(f.sorted)
        self.assertEqual((report.items, report.lists, report.holders), (12, 0, 0))

    def test_what_its_called_its_script_and_what_coins_are_kept_as(self):
        f, _r, _w = file_of(
            misc("Gold_001", name="Gold"),
            misc("Gold_010", name="Gold"),
            misc("Gold_100", name="Gold"),
            misc("Odd_Key", name="Nerano's key", script="KeyScript"),
            misc("No_Name"),
        )
        self.assertEqual(f.items["odd_key"].name, "Nerano's key")
        self.assertEqual(f.items["odd_key"].spelled, "Odd_Key")
        self.assertEqual(f.items["odd_key"].script, script_hash("keyscript"))
        self.assertEqual((f.items["no_name"].name, f.items["no_name"].script), ("No_Name", 0))
        self.assertEqual(f.items["gold_010"].kept_as, "gold_001")
        self.assertEqual(f.items["gold_100"].kept_as, "gold_001")
        self.assertEqual(f.items["gold_001"].kept_as, "gold_001")
        self.assertEqual(f.items["odd_key"].kept_as, "odd_key")
        self.assertEqual(f.data.count(b"Gold\0"), 1)  # each text once

    def test_coins_without_a_gold_001_are_themselves(self):
        f, _r, _w = file_of(misc("gold_010"))
        self.assertEqual(f.items["gold_010"].kept_as, "gold_010")

    def test_ids_with_other_letters_are_found_as_the_game_looks(self):
        """It lowercases A to Z, and nothing else; no letter stops the build."""
        ids = ("Dagon\u2019s Ring", "\u00c9p\u00e9e", "\u0160t\u00edt", "\u00f1ame")
        f, _r, _w = file_of(
            *(misc(i) for i in ids),
            *(holds("CONT", f"{i} box", (i, 1), ("Loot", 1)) for i in ids),
            levelled("Loot", [(i, 1) for i in ids]),
            levelled("\u00c9toffes", []),
        )
        self.assertEqual([f.items[i.lower()].spelled for i in ids], list(ids))
        self.assertEqual([i for i, _level in f.lists["loot"][2]], [i.lower() for i in ids])
        self.assertIn("\u00e9toffes", f.lists)
        for i in ids:
            held = f.holders[f"{i} box".lower()].entries
            self.assertEqual(held, [(i.lower(), 1), ("loot", 1)])

    def test_two_ids_the_game_cant_tell_apart_are_one(self):
        """It takes no file with two of one hash: nobody would have anything."""
        f, report, _w = file_of(misc("a/b", 1.0), misc("a\\b", 2.0), misc("c"))
        self.assertEqual((report.items, f.sorted), (2, True))
        self.assertEqual(len({r for r in f.items}), 2)

    def test_lists_keep_their_order_and_what_isnt_there(self):
        f, report, _w = file_of(
            misc("a"),
            misc("b"),
            levelled("Outer", [("B", 1), ("inner", 5), ("a", 1), ("gone", 3)], chance=20, flags=3),
            levelled("inner", [("a", 1)], flags=1),
            levelled("empty", []),
        )
        self.assertEqual(f.lists["outer"], (20, 3, [("b", 1), ("inner", 5), ("a", 1), (None, 3)]))
        self.assertEqual(f.lists["inner"], (0, 1, [("a", 1)]))
        self.assertEqual(f.lists["empty"], (0, 0, []))
        self.assertEqual(report.lists, 3)

    def test_an_id_thats_two_things_is_the_later_files(self):
        w = world(misc("thing", 1.0), clothing("thing", 0))
        for key, file in (("MISC", 0), ("CLOT", 1)):
            rec, _f = w.records[key, "thing"]
            w.records[key, "thing"] = (rec, file)
        f = File(items.build(w)[0], "thing")
        self.assertEqual(f.items["thing"].kind, "clothing")

    def test_what_people_creatures_and_containers_hold(self):
        f, report, _w = file_of(
            misc("a"),
            misc("b"),
            levelled("loot", [("a", 1), ("b", 1)]),
            holds("CONT", "Chest", ("A", 3), ("loot", 2), ("nothing", 1)),
            holds("CREA", "rat", ("loot", -2)),
            npc("bob", items=[("b", 1), ("loot", 5), ("a", -10)]),
            holds("CONT", "bare"),
        )
        self.assertEqual(f.holders["chest"], Holder(0, 0, [("a", 3), ("loot", 2)]))
        self.assertEqual(f.holders["rat"], Holder(1, 0, [("loot", -2)]))
        self.assertEqual(f.holders["bob"], Holder(2, 0, [("b", 1), ("loot", 5), ("a", -10)]))
        self.assertEqual(f.holders["bare"], Holder(0, 0, []))
        self.assertTrue(f.sorted)
        self.assertEqual((report.holders, report.entries, report.unknown), (4, 6, 1))

    def test_more_than_an_entry_fits_is_several(self):
        f, _r, _w = file_of(
            misc("a"), holds("CONT", "hoard", ("a", 70000), ("a", -32768), ("a", 32767))
        )
        self.assertEqual(
            [c for _i, c in f.holders["hoard"].entries], [32767, 32767, 4466, -32767, -1, 32767]
        )
        f, _r, _w = file_of(misc("a"), holds("CONT", "slip", ("a", 2**31 - 1), ("a", -(2**31))))
        counts = [c for _i, c in f.holders["slip"].entries]
        self.assertEqual((len(counts), sum(counts[:31]), sum(counts[31:])), (62, 10**6, -(10**6)))

    def test_a_list_isnt_picked_from_two_billion_times(self):
        """A damaged count, on a list whose pieces are each picked: the build
        went on for hours."""
        f, _r, w = file_of(
            clothing("shirt", 2),
            misc("coin"),
            levelled("wardrobe", [("shirt", 1)], flags=1),
            levelled("pocket", [("coin", 1)], flags=1),
            npc("slip", items=[("wardrobe", 2 * 10**9), ("pocket", -2 * 10**9)]),
        )
        entries = f.holders["slip"].entries
        self.assertEqual(entries, [("shirt", 1)] * MOST_PICKS + [("pocket", -MOST_PICKS)])
        seen = carried(w, w.get("NPC_", "slip"), random.Random("slip"))
        self.assertEqual(seen, {"shirt": MOST_PICKS, "coin": MOST_PICKS})

    def test_no_more_holders_than_the_game_can_number(self):
        crates = [holds("CONT", f"crate {i}") for i in range(4)]
        with mock.patch.object(items, "MOST_HOLDERS", 4):
            self.assertEqual(file_of(*crates)[1].holders, 4)
            with self.assertRaises(items.ItemsError):
                file_of(*crates, holds("CONT", "one more"))

    def test_people_have_the_clothes_theyre_drawn_in(self):
        """npcs.py and actorstats.py dress and weigh someone by carried(): a
        list that can give clothes has the same picks here."""
        records = [
            clothing("red shirt", 2),
            clothing("blue shirt", 2),
            armor("cap", 0, 5),
            misc("coin"),
            misc("key"),
            levelled("shirts", [("red shirt", 1), ("blue shirt", 1)], flags=1),
            levelled("wardrobe", [("shirts", 1), ("cap", 1)], flags=1),
            levelled("pocket", [("coin", 1), ("key", 1)], flags=1),
        ]
        people = [f"person {i}" for i in range(40)]
        pockets = [("pocket", 3), ("wardrobe", 4), ("coin", 2), ("shirts", 1)]
        f, _r, w = file_of(*records, *(npc(p, items=pockets) for p in people))
        shirts = set()
        for person in people:
            seen = carried(w, w.get("NPC_", person), random.Random(person))
            entries = f.holders[person].entries
            self.assertEqual(entries[0], ("pocket", 3))  # nothing to wear: the engine's to pick
            worn = [i for i, _c in entries if "shirt" in i or i == "cap"]
            self.assertEqual(len(worn), 5)
            for thing in ("red shirt", "blue shirt", "cap"):
                self.assertEqual(worn.count(thing), seen.get(thing, 0))
            shirts.add(tuple(worn))
        self.assertGreater(len(shirts), 5)

    def test_who_is_placed_more_than_once(self):
        gone = placed(8, "loner", (0.0, 0.0, 0.0))
        gone.append(sub("DELE", bytes(4)))
        f, _r, _w = file_of(
            npc("guard"),
            npc("loner"),
            npc("nowhere"),
            holds("CREA", "rat"),
            holds("CONT", "crate"),
            interior_with_light(
                "Hall",
                0,
                0,
                *(placed(i, "Guard", (0.0, 0.0, 0.0)) for i in (1, 2)),
                placed(3, "loner", (0.0, 0.0, 0.0)),
                placed(4, "crate", (0.0, 0.0, 0.0)),
                placed(5, "crate", (0.0, 0.0, 0.0)),
                placed(6, "rat", (0.0, 0.0, 0.0)),
                gone,
            ),
            interior_with_light("Cellar", 0, 0, placed(7, "rat", (0.0, 0.0, 0.0))),
        )
        self.assertEqual({h for h in f.holders if f.holders[h].flags}, {"guard", "rat"})


if __name__ == "__main__":
    unittest.main()

"""A made-up game of items for tools/itemref: random items, levelled lists of
them, and people, creatures and containers that hold them, placed here and
there. Written as an ESM file for OpenMW's side (world.esm), with what's
placed (placed.txt), and as the converter's pack/items.bin for Guar's.

With --files, the player's own game instead.
"""

import argparse
import random
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "converter"))

import items  # noqa: E402
from actorstats import given, item_entries  # noqa: E402
from esm import ContentFile, Header, Record, Subrecord, write_content_file, zstring  # noqa: E402
from loadorder import merge  # noqa: E402

KEPT = {*items.KINDS, "LEVI", "NPC_", "CREA", "CONT", "ACTI"}


def sub(tag, data):
    return Subrecord(tag, data)


def text(tag, words):
    return Subrecord(tag, zstring(words))


class Maker:
    def __init__(self, seed):
        self.random = random.Random(seed)
        self.items = [f"Item {i}" for i in range(48)] + ["Gold_001", *items.COINS]
        self.lists = [f"list_{i}" for i in range(16)]
        self.people = ["player", *(f"Person {i}" for i in range(16))]
        self.creatures = [f"beast_{i}" for i in range(8)]
        self.containers = [f"chest {i}" for i in range(16)]

    def case(self, name):
        """IDs are the same in any case."""
        return self.random.choice([name, name.lower(), name.upper()])

    def item(self, name):
        r = self.random
        kind = "MISC" if name.lower().startswith("gold") else r.choice(list(items.KINDS))
        weight, value = r.randint(0, 200) / 4, r.randint(0, 5000)
        tag, form = items.KINDS[kind]
        size = struct.calcsize(form)
        blank = bytes(size - struct.calcsize("<" + form[-2:]))
        data = blank + struct.pack("<" + form[-2:], weight, value) + bytes(8)
        subs = [text("NAME", name), sub(tag, data)]
        if r.random() < 0.8:
            subs.append(text("FNAM", f"the {name} of legend"))
        if kind != "MISC" and r.random() < 0.25:
            subs.append(text("SCRI", "SomeScript"))
        return Record(kind, 0, subs)

    def list(self, i):
        r = self.random
        subs = [text("NAME", self.lists[i]), sub("DATA", struct.pack("<i", r.randint(0, 3)))]
        subs.append(sub("NNAM", bytes([r.choice([0, 0, 20, 50, 90, 100])])))
        count = r.randint(0, 9)
        subs.append(sub("INDX", struct.pack("<i", count)))
        for _ in range(count):
            what = r.choice(self.items)
            if r.random() < 0.25 and i + 1 < len(self.lists):
                what = r.choice(self.lists[i + 1 :])  # never round in a circle
            elif r.random() < 0.06:
                what = "nothing there is"
            subs.append(text("INAM", self.case(what)))
            subs.append(sub("INTV", struct.pack("<H", r.choice([1, 1, 1, 3, 5, 10, 20]))))
        return Record("LEVI", 0, subs)

    def holder(self, kind, name):
        r = self.random
        subs = [text("NAME", name), text("FNAM", name)]
        for _ in range(r.randint(0, 9)):
            what = r.choice(self.lists if r.random() < 0.35 else self.items)
            if r.random() < 0.04:
                what = "nothing there is"
            count = r.choice([1, 1, 2, 3, 5, 20, 300, -1, -4, 0])
            subs.append(
                sub("NPCO", struct.pack("<i", count) + self.case(what).encode().ljust(32, b"\0"))
            )
        return Record(kind, 0, subs)

    def records(self):
        r = self.random
        out = [self.item(i) for i in self.items]
        out += [self.list(i) for i in range(len(self.lists))]
        out += [self.holder("NPC_", p) for p in self.people]
        out += [self.holder("CREA", c) for c in self.creatures]
        out += [self.holder("CONT", c) for c in self.containers]
        out.append(Record("ACTI", 0, [text("NAME", "lever")]))
        placed, number = [], 1
        for name in [*self.people[1:], *self.creatures, *self.containers, "lever"]:
            for _ in range(r.choice([1, 1, 2, 3])):
                placed.append((number, name))
                number += r.randint(1, 5)
        r.shuffle(placed)
        room = [text("NAME", "Room"), sub("DATA", struct.pack("<Iii", 1, 0, 0))]
        for number, name in placed:
            room.append(sub("FRMR", struct.pack("<I", number)))
            room.append(text("NAME", self.case(name)))
            if r.random() < 0.05:
                room.append(sub("DELE", bytes(4)))
            room.append(sub("DATA", bytes(24)))
        out.append(Record("CELL", 0, room))
        return out


def dressed(world, rec, dress):
    """A person's record with what they wear picked, as the converter has it."""
    if rec.type != "NPC_":
        return rec
    dice = random.Random((rec.string("NAME") or "").lower())
    subs = [s for s in rec.subrecords if s.tag != "NPCO"]
    for entry_id, count in item_entries(rec):
        picked = list(given(world, entry_id, count, dice))
        for item_id, many in picked if entry_id in dress else [(entry_id, count)]:
            subs.append(
                sub("NPCO", struct.pack("<i", many) + item_id.encode("cp1252").ljust(32, b"\0"))
            )
    return Record(rec.type, rec.flags, subs)


def main():
    p = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    p.add_argument("--seed", type=int, default=1)
    p.add_argument("--files", nargs="+", type=Path)
    p.add_argument("out", type=Path)
    args = p.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    made = args.out / "world.esm"
    if args.files:
        world = merge([ContentFile.load(f) for f in args.files])
    else:
        write_content_file(made, Header(), Maker(args.seed).records())
        world = merge([ContentFile.load(made)])
    data, _report = items.build(world)
    (args.out / "items.bin").write_bytes(data)
    kept = [r for (kind, *_), (r, _f) in world.records.items() if kind in KEPT and not r.deleted]
    dress = items.lists_that_dress(world)
    write_content_file(made, Header(), [dressed(world, r, dress) for r in kept])
    with open(args.out / "placed.txt", "w", encoding="cp1252") as f:
        for cell in world.cells.values():
            for (file, number), ref in cell.refs.items():
                name = next((s.zstring() for s in ref.subrecords if s.tag == "NAME"), "")
                if not any(s.tag == "DELE" for s in ref.subrecords):
                    f.write(f"{file} {number} {name}\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())

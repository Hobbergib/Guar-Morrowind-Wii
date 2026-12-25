"""Makes the game dialref compares both sides over: OUT/world.esm, for
OpenMW's own loaders, and OUT/dialogue/, what the converter makes of it for
Guar's (tools/converter/dialogue.py).

  makeworld.py [--seed N] OUT          a made-up game: people, factions, and
                                       topics whose lines ask for anything
                                       the game's do
  makeworld.py --files A.esm ... -- OUT   a real load order's
"""

import argparse
import random
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "converter"))
import dialogue  # noqa: E402
from esm import ContentFile, Header, Record, Subrecord, write_content_file, zstring  # noqa: E402
from loadorder import flatten, merge  # noqa: E402

KEPT = ("DIAL", "INFO", "NPC_", "CREA", "FACT", "GLOB", "SCPT", "CLAS", "RACE", "SKIL", "GMST")

RACES = ["Dark Elf", "Nord", "Argonian", "Khajiit", "Imperial", "Orc"]
CLASSES = ["Guard", "Pilgrim", "Smith", "Mage", "Thief", "Scout", "Noble"]
CELLS = ["Balmora", "Balmora, Council Club", "Vivec", "Vivec, Arena Pit", "Ald-ruhn", "Seyda Neen"]
WORDS = ["guard", "duty", "guild", "fighters", "mages", "latest", "rumors", "ash", "statue", "map",
         "note", "Old", "king", "the", "of", "little", "secret", "price", "on", "head"]  # fmt: skip
VARIABLES = ["talked", "state", "OrderCount", "done", "timer", "mood"]


def sub(tag, data):
    return Subrecord(tag, data)


def text(tag, value):
    return Subrecord(tag, zstring(value))


class Maker:
    def __init__(self, seed):
        self.r = random.Random(seed)
        self.factions = [f"Guild {c}" for c in "ABCDEF"]
        self.globals = [f"Global{i}" for i in range(9)] + ["Random100"]
        self.quests = [f"Q{i}_Quest" for i in range(8)]
        self.items = [f"item_{i:02d}" for i in range(10)]
        self.scripts = [f"script{i}" for i in range(6)]
        self.people = [f"person {i:02d}" for i in range(60)]
        self.creatures = [f"beast_{i}" for i in range(6)]
        self.titles = []

    def case(self, name):
        return self.r.choice([name, name, name.upper(), name.lower()])

    def rule(self, index):
        """A condition's rule and value; now and then one OpenMW can't read."""
        r = self.r
        function = r.choice(["1"] * 6 + list("2233444556789ABC"))
        op = r.choice("012345")
        value = r.choice([0, 0, 1, 1, 2, 5, 10, 30, 50, 70, 100, -1])
        name = ""
        kind = {"2": "s", "3": "s", "C": "l", "4": "J", "5": "I", "6": "D", "7": "X"}
        kind.update({"8": "F", "9": "C", "A": "R", "B": "L"})
        if function == "1":
            number = r.randint(0, 73) if r.random() < 0.97 else r.randint(74, 99)
            if r.random() < 0.3:  # the factions', which take the most working out
                number = r.choice((0, 1, 2, 2, 2, 46, 47))
            code = f"{number:02d}"
            if number == 2:
                value = r.randint(0, 3)
            elif number == 50:
                value = r.randint(0, 5)
            elif number in (39, 40, 41, 44, 45, 46, 48, 49, 58, 60, 62, 63, 71, 72):
                value = r.randint(0, 1)
        else:
            code = kind[function] + "X"
            names = {
                "2": [*self.globals, "NoSuchGlobal"], "3": VARIABLES, "C": VARIABLES,
                "4": self.quests, "5": self.items, "6": self.people + self.creatures,
                "7": self.people, "8": self.factions, "9": CLASSES, "A": RACES, "B": CELLS,
            }  # fmt: skip
            name = self.case(r.choice(names[function]))
        rule = f"{index}{function}{code}{op}{name}"
        odd = r.random()
        if odd < 0.01:
            rule = rule[:3]
        elif odd < 0.02:
            rule = rule[:4] + "7" + rule[5:]
        elif odd < 0.03:
            rule = rule[0] + "D" + rule[2:]
        elif odd < 0.04 and function != "1":
            rule = rule[:5]
        subs = [Subrecord("SCVR", rule.encode("ascii") + (b"\0" if r.random() < 0.3 else b""))]
        if r.random() < 0.15:
            subs.append(sub("FLTV", struct.pack("<f", value + r.choice([0.0, 0.5]))))
        else:
            subs.append(sub("INTV", struct.pack("<i", value)))
        return subs

    def said(self):
        r = self.r
        parts = []
        for _ in range(r.randint(2, 14)):
            word = r.choice(WORDS)
            if self.titles and r.random() < 0.3:
                word = r.choice(self.titles)
            parts.append(self.case(word) + r.choice(["", "", "", "s", ",", ".", "'s"]))
            parts.append(r.choice([" ", " ", " ", "\r\n", " (", "-", ' "']))
        return "".join(parts)

    def info(self, number, own):
        r = self.r
        maybe = lambda chance: r.random() < chance  # noqa: E731
        disposition = r.choice([0, 0, 0, 20, 30, 50, 70, 101])
        rank = r.randint(0, 9) if maybe(0.12) else -1
        sex = r.choice([0, 1]) if maybe(0.08) else -1
        player_rank = r.randint(0, 9) if maybe(0.08) else -1
        subs = [text("INAM", str(number)), text("PNAM", ""), text("NNAM", "")]
        subs.append(sub("DATA", struct.pack("<iibbbx", 0, disposition, rank, sex, player_rank)))
        for tag, chance, names in (
            ("ONAM", own, self.people + self.creatures), ("RNAM", 0.15, RACES),
            ("CNAM", 0.12, CLASSES), ("FNAM", 0.15, [*self.factions, "FFFF"]),
            ("ANAM", 0.08, CELLS), ("DNAM", 0.08, self.factions),
        ):  # fmt: skip
            if maybe(chance):
                subs.append(text(tag, self.case(r.choice(names))))
        subs.append(sub("NAME", self.said().encode("cp1252")))
        for i in range(r.choice([0, 0, 0, 1, 1, 1, 2, 2, 3, 6])):
            subs.extend(self.rule(i))
        return Record("INFO", 0, subs)

    def records(self):
        r = self.r
        out = []
        for name in self.globals:
            kind, value = r.choice([b"s", b"l", b"f"]), struct.pack("<f", 0.0)
            out.append(
                Record("GLOB", 0, [text("NAME", name), sub("FNAM", kind), sub("FLTV", value)])
            )
        for name in self.scripts:
            kinds = {v: r.choice(["short", "long", "float"]) for v in r.sample(VARIABLES, 3)}
            source = (
                f"begin {name}\r\n" + "".join(f"{k} {v}\r\n" for v, k in kinds.items()) + "end\r\n"
            )
            head = name.encode().ljust(32, b"\0") + bytes(20)
            out.append(Record("SCPT", 0, [sub("SCHD", head), sub("SCTX", source.encode())]))
        for name in self.factions:
            subs = [text("NAME", name), text("FNAM", name + " of Somewhere")]
            subs += [text("RNAM", f"{name[-1]} rank {i}") for i in range(r.choice([10, 7]))]
            ranks = [v for i in range(10) for v in (5 * i, 4 * i, 9 * i, 3 * i, 11 * i)]
            skills = [r.choice([-1, *range(27)]) for _ in range(7)]
            data = [r.randint(0, 7), r.randint(0, 7), *ranks, *skills, r.randint(0, 1)]
            subs.append(sub("FADT", struct.pack("<60i", *data)))
            for other in r.sample(self.factions, 4) + ([name] if r.random() < 0.5 else []):
                subs.append(text("ANAM", self.case(other)))
                subs.append(sub("INTV", struct.pack("<i", r.randint(-4, 4))))
            out.append(Record("FACT", 0, subs))
        for name in self.people:
            subs = [text("NAME", name), text("FNAM", name.title()), text("RNAM", r.choice(RACES))]
            subs.append(text("CNAM", self.case(r.choice(CLASSES))))
            joined = r.random() < 0.6
            subs.append(text("ANAM", self.case(r.choice(self.factions)) if joined else ""))
            if r.random() < 0.5:
                subs.append(text("SCRI", self.case(r.choice(self.scripts))))
            level, disposition, fame, rank = (
                r.randint(1, 40),
                r.randint(0, 100),
                r.randint(0, 30),
                r.randint(0, 9),
            )
            if r.random() < 0.5:
                stats = struct.pack("<h", level) + bytes(r.randint(10, 90) for _ in range(36))
                stats += struct.pack("<HHHBBBBi", 60, 50, 100, disposition, fame, rank, 0, 100)
            else:
                stats = struct.pack("<hBBB3xi", level, disposition, fame, rank, 100)
            subs += [sub("NPDT", stats), sub("FLAG", struct.pack("<i", r.randint(0, 1)))]
            subs.append(sub("AIDT", struct.pack("<HBBB3xi", 30, 30, 30, 0, 0)))
            out.append(Record("NPC_", 0, subs))
        for name in self.creatures:
            stats = struct.pack("<24i", 0, r.randint(1, 20), *([50] * 22))
            out.append(Record("CREA", 0, [text("NAME", name), sub("NPDT", stats)]))
        kinds = [(f"Greeting {i}", 2) for i in range(10)]
        for what in ("Admire", "Intimidate", "Taunt", "Bribe"):
            kinds += [(what + " Success", 3), (what + " Fail", 3)]
        kinds += [
            ("Info Refusal", 3),
            ("Service Refusal", 3),
            ("Hello", 1),
            ("Attack", 1),
            ("Q1_Quest", 4),
        ]
        while len(kinds) < 95:
            title = " ".join(r.choice(WORDS) for _ in range(r.choice([1, 1, 2, 2, 3])))
            if title.lower() not in (t.lower() for t, _k in kinds):
                kinds.append((title, 0))
                self.titles.append(title)
        number = 1
        for title, kind in kinds:
            out.append(Record("DIAL", 0, [text("NAME", title), sub("DATA", bytes([kind]))]))
            for _ in range(r.randint(2, 45)):
                info = self.info(number, 0.25)
                out.append(info)
                number += 1
        return out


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
        records = [r for r in flatten(world)[1] if r.type in KEPT]
        write_content_file(made, Header(), records)
    else:
        write_content_file(made, Header(), Maker(args.seed).records())
        world = merge([ContentFile.load(made)])
        # In the order the merge leaves them, as OpenMW's loader would.
        write_content_file(made, Header(), [r for r in flatten(world)[1] if r.type in KEPT])
    files, _report = dialogue.build(world)
    for name, data in files.items():
        path = args.out / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    return 0


if __name__ == "__main__":
    sys.exit(main())

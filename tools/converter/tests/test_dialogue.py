"""The pack's dialogue (dialogue.py). Which lines OpenMW's filter picks from it
is tools/dialref's to check, against OpenMW's own code."""

import struct
import sys
import unittest
from collections import namedtuple
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import dialogue as d  # noqa: E402
from esm import Record, Subrecord, zstring  # noqa: E402
from farrefs import name_hash  # noqa: E402
from loadorder import MergedDialogue, MergedInfo, MergedWorld  # noqa: E402
from scripts import compile_results, find_scriptc, id_hash  # noqa: E402

Head = namedtuple(
    "Head",
    "magic version race cls faction gold rank flags level disposition reputation lines conditions "
    "services fight flee alarm hello strings attributes skills points clothes",
)


def text(tag, value):
    return Subrecord(tag, zstring(value))


def info(number, said, does="", rules=(), disposition=0, rank=-1, sex=-1, player_rank=-1, **tags):
    subs = [text("INAM", str(number)), text("PNAM", ""), text("NNAM", "")]
    data = struct.pack("<iibbbx", 0, disposition, rank, sex, player_rank)
    subs.append(Subrecord("DATA", data))
    subs += [text(tag, value) for tag, value in tags.items()]
    subs.append(Subrecord("NAME", said.encode("cp1252")))
    for rule, value in rules:
        subs.append(Subrecord("SCVR", rule.encode("ascii")))
        if value is not None:
            tag, form = ("FLTV", "<f") if isinstance(value, float) else ("INTV", "<i")
            subs.append(Subrecord(tag, struct.pack(form, value)))
    if does:
        subs.append(Subrecord("BNAM", does.encode("cp1252")))
    return Record("INFO", 0, subs)


def npc(name, race="Nord", cls="Smith", faction="", rank=0, script="", female=False):
    subs = [text("NAME", name), text("FNAM", name.title()), text("RNAM", race), text("CNAM", cls)]
    subs.append(text("ANAM", faction))
    if script:
        subs.append(text("SCRI", script))
    stats = (
        struct.pack("<h", 7) + bytes([40, 41, 42, 43, 44, 45, 46, 47]) + bytes(range(27)) + b"\0"
    )
    stats += struct.pack("<HHHBBBBi", 60, 50, 100, 55, 12, rank, 0, 321)
    subs.append(Subrecord("NPDT", stats))
    subs.append(Subrecord("FLAG", struct.pack("<i", 1 if female else 0)))
    subs.append(Subrecord("AIDT", struct.pack("<HBBB3xI", 30, 20, 40, 60, 0x4001)))
    return Record("NPC_", 0, subs)


def world(topics, *records):
    w = MergedWorld()
    for title, kind, infos in topics:
        rec = Record("DIAL", 0, [text("NAME", title), Subrecord("DATA", bytes([kind]))])
        w.dialogues[title.lower()] = MergedDialogue(rec, 0, [MergedInfo(i, 0) for i in infos])
    for rec in records:
        name = rec.string("SCHD") if rec.type == "SCPT" else rec.string("NAME")
        w.records[(rec.type, name.lower())] = (rec, 0)
    return w


def _odd_rule():
    """A line whose rule's number is in superscript, which int() refuses."""
    rec = info(1, "x")
    rec.subrecords += [
        Subrecord("SCVR", b"01\xb2\xb30"),
        Subrecord("INTV", struct.pack("<i", 0)),
    ]
    return rec


class Files:
    """The files, read back."""

    def __init__(self, files):
        self.common = files[d.COMMON_NAME]
        self.speakers = files[d.SPEAKERS_NAME]
        self.answers = files[d.ANSWERS_NAME]
        self.parts = {
            name: d.SECTION.unpack_from(self.common, d.HEADER.size + d.SECTION.size * i)
            for i, name in enumerate(d.SECTIONS)
        }
        self.names = [self.string(o) for (o,) in self.rows("names", struct.Struct(">I"))]
        self.topics = [(self.string(t[0]), *t[1:]) for t in self.rows("topics", d.TOPIC_ENTRY)]
        self.lines = self.rows("lines", d.LINE)
        self.conditions = self.rows("conditions", d.CONDITION)

    def rows(self, part, entry):
        offset, count = self.parts[part]
        return [entry.unpack_from(self.common, offset + entry.size * i) for i in range(count)]

    def string(self, at, data=None):
        if data is None:
            data = self.common[self.parts["text"][0] :]
        return data[at : data.index(b"\0", at)].decode("cp1252")

    def speaker(self, name):
        found = [(o, s) for h, o, s in self.rows("speakers", d.SPEAKER_INDEX) if h == id_hash(name)]
        if not found:
            return None
        ((offset, size),) = found
        blob = self.speakers[offset : offset + size]
        got = d.SPEAKER.unpack_from(blob)
        head = Head(*got[:18], got[18:23], got[23:31], got[31:58], got[58:61], got[61])
        lines_at = d.SPEAKER.size
        asks_at = lines_at + d.LINE.size * head.lines
        strings = blob[asks_at + d.CONDITION.size * head.conditions :]
        return {
            "head": head,
            "lines": [
                d.LINE.unpack_from(blob, lines_at + d.LINE.size * i) for i in range(head.lines)
            ],
            "conditions": [
                d.CONDITION.unpack_from(blob, asks_at + d.CONDITION.size * i)
                for i in range(head.conditions)
            ],
            "strings": [self.string(at, strings) for at in head.strings],
        }

    def answer(self, line):
        """A line's text, and its programs by script."""
        size, at = line[13], line[14]
        blob = self.answers[at : at + size]
        length, count = d.ANSWER.unpack_from(blob)
        start = d.ANSWER.size + d.PROGRAM.size * count
        programs = {}
        for i in range(count):
            script, o, s = d.PROGRAM.unpack_from(blob, d.ANSWER.size + d.PROGRAM.size * i)
            programs[script] = blob[o : o + s]
        return blob[start : start + length].decode("cp1252"), programs


def compiled(jobs):
    """In place of scriptc: a program says what it was compiled for, unless
    its text is "bad"; "same" compiles alike for everyone."""
    out = []
    for script, body in jobs:
        what = body if body == b"same x" else script.encode() + b":" + body
        out.append(None if body == b"bad" else what)
    return out, []


class DialogueTests(unittest.TestCase):
    def test_who_says_what(self):
        background = [
            info(1, "I'm a smith.", CNAM="Smith"),
            info(2, "Mine!", ONAM="Bob"),
            info(3, "Anyone.", RNAM="nord", ANAM="Balmora", DNAM="Guild A"),
        ]
        topics = [
            ("Background", 0, background),
            ("Greeting 1", 2, [info(4, "Hello, %PCName.", disposition=30, rank=2, sex=1)]),
            ("Hello", 1, [info(5, "a voice")]),
            ("A_Quest", 4, [info(6, "a journal entry")]),
            ("ash statue", 0, [info(7, "No.", FNAM="FFFF", player_rank=3)]),
        ]
        w = world(topics, npc("bob"), npc("Ann", female=True))
        files, report = d.build(w)
        f = Files(files)
        # Every topic, sorted as OpenMW has them, but only what people say by themselves.
        self.assertEqual(
            [(t[0], t[3]) for t in f.topics],
            [("A_Quest", 4), ("ash statue", 0), ("Background", 0), ("Greeting 1", 2), ("Hello", 1)],
        )
        self.assertEqual([t[2] for t in f.topics], [0, 1, 2, 1, 0])
        self.assertEqual((report.topics, report.general, report.own, report.speakers), (3, 4, 1, 2))
        said = [f.answer(line)[0] for line in f.lines]
        self.assertEqual(said, ["No.", "I'm a smith.", "Anyone.", "Hello, %PCName."])
        name = f.names.index
        ash, smith, anyone, hello = f.lines
        self.assertEqual(ash[:7], (1, 0, d.ANY, d.ANY, d.NO_FACTION, d.ANY, d.ANY))
        self.assertEqual(ash[7:10], (-1, -1, 3))
        self.assertEqual(smith[:4], (2, 0, d.ANY, name("smith")))
        # Bob's own line is between them: the third is still the third.
        self.assertEqual(
            anyone[:7], (2, 2, name("nord"), d.ANY, d.ANY, name("guild a"), name("balmora"))
        )
        self.assertEqual((hello[7:10], hello[12], hello[15]), ((2, 1, -1), 30, name_hash("4")))
        bob = f.speaker("Bob")
        self.assertEqual([line[:2] for line in bob["lines"]], [(2, 1)])
        self.assertEqual(f.answer(bob["lines"][0])[0], "Mine!")
        self.assertEqual(f.speaker("ann")["lines"], [])
        self.assertIsNone(f.speaker("nobody"))

    def test_a_topics_answers_are_together(self):
        # the journal reads them in one go; what two topics share is in both
        topics = [
            ("alone", 0, [info(1, "Leave me."), info(2, "Only here.")]),
            ("rumors", 0, [info(3, "None."), info(4, "Leave me."), info(5, "Mine.", ONAM="Bob")]),
            ("work", 0, [info(6, "None."), info(7, "None.")]),
        ]
        files, report = d.build(world(topics, npc("bob")))
        f = Files(files)
        places = {}
        for line in f.lines + f.speaker("bob")["lines"]:
            places.setdefault(line[0], set()).add((line[14], line[14] + line[13]))
        at = 0
        for topic in range(3):
            for start, end in sorted(places[topic]):
                self.assertEqual(start, at)
                at = end
        self.assertEqual(at, len(f.answers))
        self.assertEqual([len(places[t]) for t in range(3)], [2, 3, 1])  # each once in its topic
        self.assertEqual(report.answers, 6)

    def test_conditions_as_openmw_reads_them(self):
        rules = [
            ("01501", 1),  # choice
            ("12sX3MyGlobal", 2),
            ("24JX0Some_Quest", 10),
            ("35IX5gold_001", 2.5),
            ("4BLX0Balmora", 0),
            ("01", 1),  # too short
            ("017", 1),
            ("01508", 1),  # no such comparison
            ("01990", 1),  # no such function
            ("0D  0x", 1),
            ("02sX0", 1),  # a global without a name
        ]
        w = world([("Topic", 0, [info(1, "?", rules=rules)])], npc("ann"))
        f = Files(d.build(w)[0])
        asks = [
            (fn, how, f.names[v] if v != d.ANY else "", value) for fn, how, v, value in f.conditions
        ]
        self.assertEqual(
            asks,
            [
                (50, 1, "", struct.pack(">i", 1)),
                (d.GLOBAL, 3, "myglobal", struct.pack(">i", 2)),
                (d.JOURNAL_INDEX, 0, "some_quest", struct.pack(">i", 10)),
                (d.ITEM, 5 | d.FLOAT, "gold_001", struct.pack(">f", 2.5)),
                (d.NOT_CELL, 0, "balmora", struct.pack(">i", 0)),
            ],
        )
        self.assertEqual((f.lines[0][10], f.lines[0][11]), (5, 0))

    def test_a_speaker(self):
        fact = Record(
            "FACT",
            0,
            [
                text("NAME", "Guild A"),
                text("FNAM", "The A Guild"),
                *(text("RNAM", f"Rank {i}") for i in range(8)),
                Subrecord("FADT", struct.pack("<60i", 1, 2, *range(50), 3, -1, 5, 6, 7, 8, 26, 1)),
                text("ANAM", "guild b"),
                Subrecord("INTV", struct.pack("<i", 2)),
                text("ANAM", "Guild B"),
                Subrecord("INTV", struct.pack("<i", -3)),
                text("ANAM", "guild a"),
                Subrecord("INTV", struct.pack("<i", 4)),
            ],
        )
        other = Record("FACT", 0, [text("NAME", "Guild B"), text("FNAM", "The B Guild")])
        stats = Subrecord("NPDT", struct.pack("<24i", 0, 9, *range(22)))
        beast = Record("CREA", 0, [text("NAME", "beast"), text("FNAM", "Beast"), stats])
        w = world(
            [("Topic", 0, [info(1, "Grr", ONAM="beast")])],
            npc("Ann", faction="guild a", rank=3, script="AnnScript", female=True),
            fact, other, beast, Record("CREA", 0, [text("NAME", "mute")]),
            Record("CLAS", 0, [text("NAME", "smith"), text("FNAM", "Blacksmith")]),
            Record("RACE", 0, [text("NAME", "nord"), text("FNAM", "Nord of Skyrim")]),
        )  # fmt: skip
        f = Files(d.build(w)[0])
        ann = f.speaker("ann")
        self.assertEqual(
            ann["strings"], ["Ann", "Blacksmith", "Nord of Skyrim", "Rank 3", "annscript"]
        )
        head = ann["head"]
        self.assertEqual([f.names[i] for i in head[2:5]], ["nord", "smith", "guild a"])
        self.assertEqual((head.gold, head.rank, head.flags), (321, 3, d.NPC | d.FEMALE))
        self.assertEqual((head.level, head.disposition, head.reputation), (7, 55, 12))
        self.assertEqual((head.services, *head[14:18]), (0x4001, 20, 40, 60, 30))
        self.assertEqual(head.attributes, (40, 41, 42, 43, 44, 45, 46, 47))
        self.assertEqual(head.skills, tuple(range(27)))
        self.assertEqual(head.points, (60, 50, 100))  # health, magicka, fatigue
        grr = f.speaker("beast")
        self.assertEqual((grr["head"].flags, grr["head"].level, len(grr["lines"])), (0, 9, 1))
        self.assertEqual(grr["head"].points, (8, 9, 10))
        self.assertIsNone(f.speaker("mute"))  # a creature with nothing to say

        offset, count = f.parts["factions"]
        self.assertEqual(count, 2)
        a = d.FACTION.unpack_from(f.common, offset)
        self.assertEqual((f.names[a[0]], a[1:11]), ("guild a", (1, 2, 3, -1, 5, 6, 7, 8, 26, 1)))
        self.assertEqual(
            [f.string(a[11]), f.string(a[12]), f.string(a[21])], ["The A Guild", "Rank 0", ""]
        )
        rank = d.RANK.unpack_from(f.common, offset + d.FACTION.size + d.RANK.size * 2)
        self.assertEqual(rank, (10, 11, 12, 13, 14))
        towards = [(f.names[n], v) for n, v in f.rows("reactions", d.REACTION)][
            a[22] : a[22] + a[23]
        ]
        self.assertEqual(towards, [("guild a", 4), ("guild b", -3)])  # the lowest of two

    def test_what_the_player_wears(self):
        def item(kind, name, type_, value):
            data = struct.pack("<ifH" if kind == "CLOT" else "<ifi", type_, 1.0, value)
            tag = "CTDT" if kind == "CLOT" else "AODT"
            return Record(kind, 0, [text("NAME", name), Subrecord(tag, data + bytes(8))])

        player = npc("player")
        for name in ("Pants", "Shirt", "better shirt", "helm", "a book", "nothing"):
            carried = struct.pack("<i32s", 1, name.encode())
            player.subrecords.append(Subrecord("NPCO", carried))
        items = [
            item("CLOT", "pants", 0, 4),
            item("CLOT", "shirt", 2, 4),
            item("CLOT", "better shirt", 2, 9),
            item("ARMO", "helm", 0, 30),
            Record("BOOK", 0, [text("NAME", "a book")]),
        ]
        f = Files(d.build(world([], player, npc("bob"), *items))[0])
        self.assertEqual(f.speaker("player")["head"].clothes, 4 + 9 + 30)  # one of each kind
        self.assertEqual(f.speaker("bob")["head"].clothes, 0)

    def test_a_damaged_condition(self):
        self.assertEqual(d.conditions(_odd_rule()), [])

    def test_quests(self):
        def entry(number, index, said, status=None):
            rec = info(number, said, disposition=index)
            if status:
                rec.subrecords.append(Subrecord(status, b"\1"))
            return rec

        topics = [
            ("B_Quest", 4, [entry(1, 0, "The Ring", "QSTN"), entry(2, 10, "I found it.")]),
            ("a_quest", 4, [entry(3, 5, "Done.", "QSTF"), entry(4, 0, "the ring", "QSTN")]),
            ("C_Quest", 4, [entry(5, 1, "Again.", "QSTR"), entry(6, 7, "")]),
            ("Topic", 0, [info(7, "Done.")]),
        ]
        files, report = d.build(world(topics))
        f, data = Files(files), files[d.QUESTS_NAME]
        magic, version, count = d.HEADER.unpack_from(data)
        self.assertEqual((magic, version, count), (b"GDLQ", 2, 3))
        entries, size = struct.unpack_from(">II", data, 8)
        at = 16 + d.QUEST.size * count
        strings = data[at + d.ENTRY.size * entries :]
        self.assertEqual((entries, len(strings)), (6, size))
        quests = [d.QUEST.unpack_from(data, 16 + d.QUEST.size * i) for i in range(count)]
        self.assertEqual([q[0] for q in quests], sorted(name_hash(t[0]) for t in topics[:3]))
        by_id = {f.string(q[1], strings): q for q in quests}
        self.assertEqual(set(by_id), {"a_quest", "b_quest", "c_quest"})
        a, b, c = (by_id[name] for name in ("a_quest", "b_quest", "c_quest"))
        self.assertEqual([f.string(q[2], strings) for q in (a, b, c)], ["the ring", "The Ring", ""])
        self.assertEqual(a[5], b[5])  # of the same name
        self.assertNotEqual(a[5], c[5])
        rows = [d.ENTRY.unpack_from(data, at + d.ENTRY.size * i) for i in range(entries)]

        def of(quest):
            out = []
            for index, number, text, status in rows[quest[3] : quest[3] + quest[4]]:
                out.append((index, number, f.string(text, strings), status))
            return out

        self.assertEqual(
            of(a),
            [(5, name_hash("3"), "Done.", d.FINISHED), (0, name_hash("4"), "the ring", d.NAME)],
        )
        self.assertEqual(of(b)[1], (10, name_hash("2"), "I found it.", d.PLAIN))
        self.assertEqual([(e[2], e[3]) for e in of(c)], [("Again.", d.RESTART), ("", d.PLAIN)])
        self.assertEqual((report.quests, report.entries), (3, 6))

    def test_results(self):
        script = b"begin AnnScript\r\nshort x ; a comment\r\n  float timer\r\nend"
        subs = [Subrecord("SCHD", b"AnnScript".ljust(52, b"\0")), Subrecord("SCTX", script)]
        does = ["set X to 1", "set y to 1", "same x", "bad", " \r\n"]
        lines = [info(i, said, does=what) for i, (said, what) in enumerate(zip("abcde", does))]
        lines.append(info(6, "f", does="set x to 2", ONAM="Ann"))
        lines.append(info(7, "a", does="set X to 1"))
        ann = npc("ann", script="annscript")
        w = world([("Topic", 0, lines)], ann, npc("bob"), Record("SCPT", 0, subs))
        files, report = d.build(w, compiled)
        f = Files(files)
        a, b, c, bad, nothing, again = f.lines
        ann = name_hash("annscript")
        # Whoever has the variable runs it their own way; the others as it is without.
        self.assertEqual(f.answer(a)[1], {0: b":set X to 1", ann: b"annscript:set X to 1"})
        self.assertEqual(f.answer(b)[1], {0: b":set y to 1"})
        self.assertEqual(f.answer(c)[1], {0: b"same x"})  # once, as it's the same
        self.assertEqual(f.answer(bad), ("d", {}))
        self.assertEqual(f.answer(nothing), ("e", {}))
        self.assertEqual(f.answer(f.speaker("ann")["lines"][0])[1], {0: b"annscript:set x to 2"})
        self.assertEqual(a[13:15], again[13:15])  # the same answer is kept once
        self.assertEqual((report.results, report.failed), (6, 1))
        for line in f.lines:  # programs are read where they are
            for _script, at, _size in (
                d.PROGRAM.unpack_from(f.answers, line[14] + d.ANSWER.size + d.PROGRAM.size * i)
                for i in range(d.ANSWER.unpack_from(f.answers, line[14])[1])
            ):
                self.assertEqual((line[14] + at) % 4, 0)
        # Without the compiler the texts are there all the same.
        self.assertEqual(Files(d.build(w)[0]).answer(a)[0], "a")

    def test_a_variable_hundreds_of_scripts_have(self):
        # As a mod's response for anyone, that sets one like Morrowind.esm's
        # NoLore: a program for each, the same ones there once.
        records = []
        for i in range(700):
            name = f"Script{i}"
            text_ = f"begin {name}\nshort nolore\nend".encode()
            head = Subrecord("SCHD", name.encode().ljust(52, b"\0"))
            records.append(Record("SCPT", 0, [head, Subrecord("SCTX", text_)]))
            records.append(npc(f"npc{i}", script=name))

        def alike(jobs):
            return [b"GSC" * 100 if script else None for script, _text in jobs], []

        w = world([("Topic", 0, [info(1, "a", does="set nolore to 1")])], *records)
        f = Files(d.build(w, alike)[0])
        programs = f.answer(f.lines[0])[1]
        self.assertEqual((len(programs), set(programs.values())), (700, {b"GSC" * 100}))
        self.assertLess(len(f.answers), 700 * 9 + 400)

        def different(jobs):
            return [script.encode() * 50 for script, _text in jobs], []

        with self.assertRaisesRegex(d.DialogueError, "too much"):  # said, not struct.error
            d.build(w, different)

    def test_names_that_arent_words(self):
        # Those OpenMW's scanner takes: digits first, a comma after, a quirk
        script = b"begin OddScript\nshort 2ndTime\nshort done,\nshort x-y\nend"
        subs = [Subrecord("SCHD", b"OddScript".ljust(52, b"\0")), Subrecord("SCTX", script)]
        does = ["set 2ndtime to 1", "set done to 1", "set X-Y to 1", "set other to 1"]
        lines = [info(i, str(i), does=what) for i, what in enumerate(does)]
        w = world([("Topic", 0, lines)], npc("odd", script="oddscript"), Record("SCPT", 0, subs))
        f = Files(d.build(w, compiled)[0])
        odd = name_hash("oddscript")
        self.assertEqual([odd in f.answer(line)[1] for line in f.lines], [True] * 3 + [False])

    def test_other_languages(self):
        # Topics in the order the Wii looks them up in: only A to Z are the
        # same as a to z. And a letter Windows-1252 hasn't doesn't stop it.
        titles = ["\u00e9p\u00e9e", "\u00c9pave", "Zebra", "\u00d6l", "alpha", "\u00e2ge"]
        lost = info(1, "x")
        lost.subrecords.append(Subrecord("ANAM", b"Chu\x9d\0"))
        w = world([(t, 0, [lost] if t == "alpha" else [info(1, "x")]) for t in titles])
        f = Files(d.build(w)[0])
        self.assertEqual(
            [t[0] for t in f.topics],
            ["alpha", "Zebra", "\u00c9pave", "\u00d6l", "\u00e2ge", "\u00e9p\u00e9e"],
        )
        w = world([("\u00c9TUDE", 4, [info(1, "x")])])
        quests = d.build(w)[0][d.QUESTS_NAME]
        (hashed,) = struct.unpack_from(">I", quests, d.HEADER.size + 8)
        self.assertEqual(hashed, name_hash("\u00c9TUDE"))

    def test_the_dead(self):
        dead = npc("dead")
        stats = bytearray(dead.first("NPDT").data)
        struct.pack_into("<H", stats, 38, 0)
        dead.first("NPDT").data = bytes(stats)
        f = Files(d.build(world([], dead, npc("ann")))[0])
        flags = [f.speaker(name)["head"].flags for name in ("dead", "ann")]
        self.assertEqual(flags, [d.NPC | d.IS_DEAD, d.NPC])  # and nothing else

    @unittest.skipIf(find_scriptc() is None, "needs scriptc (make scriptc)")
    def test_openmws_compiler(self):
        subs = [Subrecord("SCHD", b"AnnScript".ljust(52, b"\0"))]
        subs.append(Subrecord("SCTX", b"begin AnnScript\r\nshort x\r\nend AnnScript\r\n"))
        w = world([], npc("ann", script="annscript"), Record("SCPT", 0, subs))
        jobs = [
            ("annscript", b"set x to 1"),
            ("", b'Choice "Yes" 1 "No" 2\r\nGoodbye'),
            ("", b"short y"),
        ]
        done, said = compile_results(w, find_scriptc(), jobs)
        self.assertEqual(
            [gsc is not None and gsc[:4] == b"GSCR" for gsc in done], [True, True, False]
        )
        self.assertIn("Local variables cannot be declared", " ".join(said))


if __name__ == "__main__":
    unittest.main()

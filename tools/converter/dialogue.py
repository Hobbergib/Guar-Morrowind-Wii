"""The game's dialogue for the Wii, by who can say it.

When you talk to someone, OpenMW runs its filter (apps/openmw/mwdialogue/
filter.cpp) over every response in the game to find their greeting and what
they'll talk about. Most of them name the one person who says them, so here
each speaker has their own, and only the 6,000 that don't are looked through
for everyone (docs/formats.md, "Dialogue"):

- dialogue/common.gdl: the topics, the responses that don't name their
  speaker, what each asks for, and the factions;
- dialogue/speakers.bin: what each NPC (and each creature with something to
  say) is, and the responses that name them;
- dialogue/answers.bin: each response's text and what it does (its result,
  compiled as OpenMW compiles it), read when it's said;
- dialogue/quests.bin: the quests and their journal entries, texts and all:
  the journal lays out every page it has as it's opened.

The voice topics (Hello, Idle, Attack...) aren't in them yet: they come with
the voices.
"""

from __future__ import annotations

import re
import struct
from collections.abc import Callable
from dataclasses import dataclass, field
from typing import Optional

from actorstats import NPC_FEMALE, npc_attributes, npc_skills
from esm import ENCODING
from farrefs import name_hash
from scripts import id_hash

COMMON_NAME = "dialogue/common.gdl"
SPEAKERS_NAME = "dialogue/speakers.bin"
ANSWERS_NAME = "dialogue/answers.bin"
QUESTS_NAME = "dialogue/quests.bin"
COMMON_MAGIC, SPEAKER_MAGIC, QUESTS_MAGIC, VERSION = b"GDLC", b"GDLS", b"GDLQ", 1
QUESTS_VERSION = 2

TOPIC, VOICE, GREETING, PERSUASION, JOURNAL = 0, 1, 2, 3, 4  # ESM::Dialogue::Type
TALKED = (TOPIC, GREETING, PERSUASION)

ANY, NO_FACTION = 0xFFFF, 0xFFFE  # a line's race, class, faction... that isn't asked for

HEADER = struct.Struct(">4sHH")
SECTION = struct.Struct(">II")  # offset, count
SECTIONS = ("names", "topics", "lines", "conditions", "factions", "reactions", "speakers", "text")
TOPIC_ENTRY = struct.Struct(">IHHB3x")  # title, first line, lines, type
LINE = struct.Struct(">HHHHHHHbbbBHhHII")  # 32 bytes
CONDITION = struct.Struct(">BBH4s")  # function, comparison (| FLOAT), variable, value
FLOAT = 0x80
FACTION = struct.Struct(">HBB7bBI10IHH")  # its ranks' RANKs follow
RANK = struct.Struct(">BBBBh")
REACTION = struct.Struct(">Hh")
SPEAKER_INDEX = struct.Struct(">QII")
SPEAKER = struct.Struct(">4sHHHHHbBhBBHHI4BHHHHH8B27BxHHHH2x")
NPC, FEMALE, TRAVELS, IS_DEAD = 1, 2, 4, 8  # a speaker's flags
ANSWER = struct.Struct(">HH")  # its text's length, programs
PROGRAM = struct.Struct(">IHH")  # the speaker's script (0: any other), offset, size
QUEST = struct.Struct(">IIIHHHH")  # its ID's hash, ID, name, first entry, entries, namesakes, 0
ENTRY = struct.Struct(">iIIBxxx")  # its index, its ID's hash, its text, what it is
PLAIN, NAME, FINISHED, RESTART = 0, 1, 2, 3  # ESM::DialInfo::QuestStatus

# ESM::DialogueCondition's functions after the numbered ones (0 to 73)
LAST_NUMBERED = 73
GLOBAL, LOCAL, JOURNAL_INDEX, ITEM, DEAD, NOT_ID, NOT_FACTION, NOT_CLASS, NOT_RACE = range(74, 83)
NOT_CELL, NOT_LOCAL = 83, 84
NAMED = {
    "2": GLOBAL, "3": LOCAL, "4": JOURNAL_INDEX, "5": ITEM, "6": DEAD, "7": NOT_ID,
    "8": NOT_FACTION, "9": NOT_CLASS, "A": NOT_RACE, "B": NOT_CELL, "C": NOT_LOCAL,
}  # fmt: skip

Compile = Callable[[list[tuple[str, bytes]]], tuple[list[Optional[bytes]], list[str]]]

_LOWER = bytes(c + 32 if 65 <= c <= 90 else c for c in range(256))
# OpenMW's scanner: commas and colons are spaces too, and a name can begin
# with a digit or have other characters in it (_names_one_of).
_DECLARATION = re.compile(rb'^[\s,:]*(?:short|long|float)[\s,:]+"?([^\s;",:]+)', re.I | re.M)
_WORD = re.compile(rb"[a-z_][a-z0-9_]*")


class DialogueError(Exception):
    """The dialogue doesn't fit the pack's format."""


def lower(text: str) -> str:
    """An ID as OpenMW compares them: only ASCII letters lowercased."""
    return "".join(chr(ord(c) + 32) if "A" <= c <= "Z" else c for c in text)


def _bytes(text: str) -> bytes:
    return text.encode(ENCODING, "replace")


def _raw(rec, tag: str) -> bytes:
    """A text subrecord's bytes, up to its NUL."""
    sub = rec.first(tag)
    return sub.data.split(b"\0")[0] if sub is not None else b""


def _id(rec, tag: str) -> str:
    return lower(rec.string(tag) or "")


def topic_type(dialogue) -> int:
    data = dialogue.record.first("DATA")
    return data.data[0] if data is not None and data.data else TOPIC


@dataclass(frozen=True)
class Condition:
    function: int
    comparison: int  # 0 =, 1 !=, 2 >, 3 >=, 4 <, 5 <=
    variable: str
    value: int | float


def conditions(rec) -> list[Condition]:
    """A response's SCVR rules, as OpenMW's DialogueCondition::load reads
    them; those it can't read are ignored, as there."""
    out = []
    subs = rec.subrecords
    for sub, after in zip(subs, subs[1:] + [None]):
        if sub.tag != "SCVR":
            continue
        rule = sub.data.split(b"\0")[0].decode(ENCODING, "replace")
        if len(rule) < 5 or rule[4] not in "012345":
            continue
        if rule[1] == "1":
            function = int(rule[2:4]) if rule[2:4].isdecimal() else -1
            if not 0 <= function <= LAST_NUMBERED:
                continue
        elif rule[1] in NAMED and len(rule) > 5:
            function = NAMED[rule[1]]
        else:
            continue
        if after is None or after.tag not in ("INTV", "FLTV") or len(after.data) < 4:
            continue
        value = struct.unpack("<i" if after.tag == "INTV" else "<f", after.data[:4])[0]
        out.append(Condition(function, int(rule[4]), lower(rule[5:]), value))
    return out


@dataclass
class Report:
    topics: int = 0
    general: int = 0  # responses for anyone who fits
    own: int = 0  # responses that name their speaker
    speakers: int = 0
    answers: int = 0
    longest_answer: int = 0
    quests: int = 0
    entries: int = 0  # in the journal
    results: int = 0  # responses that do something
    failed: int = 0  # whose result doesn't compile (OpenMW ignores those too)
    messages: list[str] = field(default_factory=list)


class _Strings:
    """NUL-terminated strings, each once."""

    def __init__(self):
        self.data = bytearray(b"\0")
        self.at: dict[bytes, int] = {b"": 0}

    def add(self, text: bytes) -> int:
        if text not in self.at:
            self.at[text] = len(self.data)
            self.data += text + b"\0"
        return self.at[text]


class _Answers:
    """dialogue/answers.bin: the texts and compiled results, each once in its
    topic. A topic's are together, so that the journal can read what was said
    about one in one go (game/journaltext.c)."""

    def __init__(self):
        self.data = bytearray()
        self.at: dict[bytes, int] = {}  # the topic's
        self.count = self.longest = 0

    def begin_topic(self) -> None:
        self.at.clear()

    def add(self, text: bytes, programs: list[tuple[int, bytes]]) -> tuple[int, int]:
        body = text + b"\0"
        at = ANSWER.size + PROGRAM.size * len(programs)
        body += bytes(-(at + len(body)) % 4)
        table, places = b"", {}  # the same for several scripts is there once
        for script, gsc in programs:
            if gsc not in places:
                places[gsc] = at + len(body)
                body += gsc + bytes(-len(gsc) % 4)
            if places[gsc] + len(gsc) > 0xFFFF:
                break
            table += PROGRAM.pack(script, places[gsc], len(gsc))
        if at + len(body) > 0xFFFF:
            raise DialogueError(
                f"a response that begins {text[:40].decode(ENCODING, 'replace')!r} does too much "
                f"for the format: {at + len(body)} bytes, for {len(programs)} scripts"
            )
        blob = ANSWER.pack(len(text), len(programs)) + table + body
        self.longest = max(self.longest, len(blob))
        if blob not in self.at:
            self.at[blob] = len(self.data)
            self.data += blob
            self.count += 1
        return self.at[blob], len(blob)


def _names_one_of(variables: set[bytes], words: set[bytes], text: bytes) -> bool:
    """Whether a result may use one of a script's variables: by its words,
    or for a name that isn't an ordinary word, by its being in the text."""
    return bool(variables & words) or any(v in text for v in variables if not _WORD.fullmatch(v))


class _Results:
    """The responses' results, compiled. A script's variables are its
    speaker's script's in OpenMW: for a response anyone can say, each script
    with a variable its result names compiles it its own way."""

    def __init__(self, world, lines, compile_: Compile | None, report: Report):
        self.of: dict[tuple[bytes, str], list[tuple[int, bytes]]] = {}
        scripts: dict[str, set[bytes]] = {}  # an actor's script -> its variables
        self.script_of: dict[str, str] = {}
        for (kind, *_), (rec, _file) in world.records.items():
            if kind in ("NPC_", "CREA") and not rec.deleted and _id(rec, "SCRI"):
                self.script_of[_id(rec, "NAME")] = _id(rec, "SCRI")
        for name in set(self.script_of.values()):
            rec = world.get("SCPT", name)
            text = _raw(rec, "SCTX").translate(_LOWER) if rec is not None else b""
            scripts[name] = set(_DECLARATION.findall(text))
        jobs: dict[tuple[str, bytes], int] = {}
        wanted: dict[tuple[bytes, str], list[str]] = {}
        for actor, rec in lines:
            text = _raw(rec, "BNAM")
            if not text.strip():
                continue
            report.results += 1
            speaker = self.script_of.get(actor, "") if actor else None
            key = (text, speaker if speaker is not None else "*")
            if key in wanted:
                continue
            if speaker is None:
                words = set(_WORD.findall(text.translate(_LOWER)))
                low = text.translate(_LOWER)
                named = [
                    n for n, variables in scripts.items() if _names_one_of(variables, words, low)
                ]
                wanted[key] = ["", *sorted(named)]
            else:
                wanted[key] = [speaker]
            for script in wanted[key]:
                jobs.setdefault((script, text), len(jobs))
        compiled, report.messages = compile_(list(jobs)) if compile_ else ([None] * len(jobs), [])
        for key, names in wanted.items():
            programs = [(name, compiled[jobs[(name, key[0])]]) for name in names]
            base = programs[0][1]
            if base is None and all(gsc is None for _name, gsc in programs):
                report.failed += 1 if compile_ else 0
            kept = [(0, base)] if base is not None else []
            # Its own way only where that isn't the same code.
            kept += [(name_hash(n), g) for n, g in programs[1:] if g is not None and g != base]
            self.of[key] = kept

    def programs(self, actor: str, rec) -> list[tuple[int, bytes]]:
        speaker = self.script_of.get(actor, "") if actor else "*"
        return self.of.get((_raw(rec, "BNAM"), speaker), [])


def _line(
    topic: int, order: int, rec, names: dict[str, int], first: int, count: int, answer
) -> bytes:
    data = rec.first("DATA")
    disposition, rank, sex, player_rank = (0, -1, -1, -1)
    if data is not None and len(data.data) >= 11:
        disposition, rank, sex, player_rank = struct.unpack_from("<ibbb", data.data, 4)

    def name(tag: str) -> int:
        text = _id(rec, tag)
        return names[text] if text else ANY

    faction = NO_FACTION if _id(rec, "FNAM") == "ffff" else name("FNAM")
    return LINE.pack(
        topic,
        order,
        name("RNAM"),
        name("CNAM"),
        faction,
        name("DNAM"),
        name("ANAM"),
        rank,
        sex,
        player_rank,
        count,
        first,
        max(-32768, min(32767, disposition)),
        answer[1],
        answer[0],
        name_hash(rec.string("INAM") or ""),
    )


def _condition(c: Condition, names: dict[str, int]) -> bytes:
    is_float = isinstance(c.value, float)
    value = struct.pack(">f" if is_float else ">i", c.value)
    variable = names[c.variable] if c.variable else ANY
    return CONDITION.pack(c.function, c.comparison | (FLOAT if is_float else 0), variable, value)


def _worn(world, rec) -> int:
    """What the clothes and armor someone carries are worth, a piece of each
    kind: what they have on, which people remark on. OpenMW dresses the player
    in their record's (MechanicsManager::buildPlayer)."""
    worth: dict[tuple[str, int], int] = {}
    for sub in rec.subrecords:
        if sub.tag != "NPCO" or len(sub.data) < 5:
            continue
        item = sub.data[4:36].split(b"\0")[0].decode(ENCODING, "replace")
        for kind, tag, form in (("CLOT", "CTDT", "<ifH"), ("ARMO", "AODT", "<ifi")):
            found = world.get(kind, item)
            data = found.first(tag) if found is not None else None
            if data is not None and len(data.data) >= struct.calcsize(form):
                type_, _weight, value = struct.unpack_from(form, data.data)
                worth[(kind, type_)] = max(worth.get((kind, type_), 0), value)
    return max(0, sum(worth.values()))


def _speaker(world, rec, names, strings_of, own: bytes, asks: bytes) -> bytes:
    """What the dialogue asks about one NPC or creature, and its own lines."""
    npc = rec.type == "NPC_"
    stats, aidt = rec.first("NPDT"), rec.first("AIDT")
    npdt = stats.data if stats is not None else b""
    hello, fight, flee, alarm, services = 0, 0, 0, 0, 0
    if aidt is not None and len(aidt.data) >= 12:
        hello, fight, flee, alarm, services = struct.unpack_from("<HBBB3xI", aidt.data)
    level = disposition = reputation = gold = 0
    health = magicka = fatigue = 0  # 0 for an NPC whose stats the game works out
    rank, flags = -1, 0
    attributes, skills = [0] * 8, [0] * 27
    if npc:
        flag = rec.first("FLAG")
        female = flag is not None and flag.data and flag.data[0] & NPC_FEMALE
        flags = NPC | (FEMALE if female else 0)
        if len(npdt) >= 52:
            (level,) = struct.unpack_from("<h", npdt)
            disposition, reputation, rank = (
                npdt[44],
                npdt[45],
                struct.unpack_from("<b", npdt, 46)[0],
            )
            health, magicka, fatigue = struct.unpack_from("<HHH", npdt, 38)
            (gold,) = struct.unpack_from("<i", npdt, 48)
        elif len(npdt) >= 12:
            level, disposition, reputation, rank = struct.unpack_from("<hBBb", npdt)
            (gold,) = struct.unpack_from("<i", npdt, 8)
        if not _id(rec, "ANAM"):
            rank = -1  # NPC::getFactionRank
        attributes = [max(0, min(255, int(a))) for a in npc_attributes(world, rec)]
        skills = [max(0, min(255, int(s))) for s in npc_skills(world, rec)]
    elif len(npdt) >= 96:  # CREA: type, level, 8 attributes, health... gold last
        level = max(-32768, min(32767, struct.unpack_from("<i", npdt, 4)[0]))
        attributes = [max(0, min(255, a)) for a in struct.unpack_from("<8i", npdt, 8)]
        points = struct.unpack_from("<3i", npdt, 40)
        health, magicka, fatigue = (max(0, min(0xFFFF, v)) for v in points)
        (gold,) = struct.unpack_from("<i", npdt, 92)
    if any(s.tag == "DODT" for s in rec.subrecords):
        flags |= TRAVELS
    if len(npdt) >= (52 if npc else 96) and health == 0:
        flags |= IS_DEAD  # as cells.py has them

    def index(tag: str) -> int:
        text = _id(rec, tag) if npc else ""
        return names[text] if text else ANY

    strings = _Strings()
    texts = [_raw(rec, "FNAM"), *strings_of(rec, rank), _bytes(_id(rec, "SCRI"))]
    at = [strings.add(t) for t in texts]  # name, class, race, rank, script
    head = SPEAKER.pack(
        SPEAKER_MAGIC,
        VERSION,
        index("RNAM"),
        index("CNAM"),
        index("ANAM"),
        max(0, min(0xFFFF, gold)),
        rank,
        flags,
        level,
        disposition,
        reputation,
        len(own) // LINE.size,
        len(asks) // CONDITION.size,
        services,
        fight,
        flee,
        alarm,
        min(255, hello),
        *at,
        *attributes,
        *skills,
        health,
        magicka,
        fatigue,
        min(0xFFFF, _worn(world, rec)),
    )
    body = head + own + asks + bytes(strings.data)
    return body + bytes(-len(body) % 4)


def _faction(rec, names, text: _Strings, reactions: bytearray) -> bytes:
    fadt = rec.first("FADT")
    data = fadt.data if fadt is not None and len(fadt.data) >= 240 else bytes(240)
    values = struct.unpack_from("<60i", data)  # 2 attributes, 10 x 5, 7 skills, hidden
    ranks = [_raw_sub(s) for s in rec.subrecords if s.tag == "RNAM"][:10]
    ranks += [b""] * (10 - len(ranks))
    towards: dict[str, int] = {}
    subs = rec.subrecords
    for sub, after in zip(subs, subs[1:] + [None]):
        if sub.tag == "ANAM" and after is not None and after.tag == "INTV":
            other = lower(sub.data.split(b"\0")[0].decode(ENCODING, "replace"))
            (value,) = struct.unpack_from("<i", after.data)
            towards[other] = min(value, towards.get(other, value))  # the lowest, as OpenMW
    first = len(reactions) // REACTION.size
    for other, value in sorted(towards.items()):
        if other in names:
            reactions += REACTION.pack(names[other], max(-32768, min(32767, value)))
    clamp = lambda v: max(0, min(255, v))  # noqa: E731
    head = FACTION.pack(
        names[_id(rec, "NAME")],
        clamp(values[0]),
        clamp(values[1]),
        *(max(-1, min(127, v)) for v in values[52:59]),
        1 if values[59] else 0,
        text.add(_raw(rec, "FNAM")),
        *(text.add(r) for r in ranks),
        first,
        len(reactions) // REACTION.size - first,
    )
    rows = b"".join(
        RANK.pack(*(clamp(v) for v in row[:4]), max(-32768, min(32767, row[4])))
        for row in (values[2 + 5 * i : 7 + 5 * i] for i in range(10))
    )
    return head + rows


def _raw_sub(sub) -> bytes:
    return sub.data.split(b"\0")[0]


def _status(rec) -> int:
    """What a journal entry is, as OpenMW's DialInfo::load reads it."""
    status = PLAIN
    for sub in rec.subrecords:
        status = {"QSTN": NAME, "QSTF": FINISHED, "QSTR": RESTART}.get(sub.tag, status)
    return status


def _quests(ordered, report: Report) -> bytes:
    """dialogue/quests.bin: the journal topics, sorted by their IDs' hashes.
    Quests of one name (whatever its case) are told apart by nobody who reads
    the journal: OpenMW begins them all again together (Journal::addEntry)."""
    text, entries, rows = _Strings(), bytearray(), {}
    namesakes: dict[bytes, int] = {}
    for key, dialogue in ordered:
        first, name = len(entries) // ENTRY.size, None
        for info in dialogue.infos:
            rec, data = info.record, info.record.first("DATA")
            index = struct.unpack_from("<i", data.data, 4)[0] if data and len(data.data) >= 8 else 0
            status, said = _status(rec), _raw(rec, "NAME")
            if status == NAME and name is None:
                name = said
            number = name_hash(rec.string("INAM") or "")
            entries += ENTRY.pack(index, number, text.add(said), status)  # 0, "": isn't shown
        name = name or b""
        same = namesakes.setdefault(name.translate(_LOWER), len(namesakes))
        count = len(entries) // ENTRY.size - first
        rows[name_hash(key)] = QUEST.pack(
            name_hash(key), text.add(_bytes(lower(key))), text.add(name), first, count, same, 0
        )
    report.quests, report.entries = len(rows), len(entries) // ENTRY.size
    if report.entries > 0xFFFF:
        raise DialogueError(f"{report.entries} journal entries: more than the format has room for")
    head = HEADER.pack(QUESTS_MAGIC, QUESTS_VERSION, len(rows))
    head += struct.pack(">II", report.entries, len(text.data))
    return head + b"".join(rows[k] for k in sorted(rows)) + bytes(entries) + bytes(text.data)


def _names(world, dialogues) -> dict[str, int]:
    """Everything the lines name, sorted: their variables, races, classes,
    factions and cells, and those of who speaks. By name, its index."""
    found = set()
    for d in dialogues:
        for info in d.infos:
            found.update(_id(info.record, tag) for tag in ("RNAM", "CNAM", "FNAM", "DNAM", "ANAM"))
            found.update(c.variable for c in conditions(info.record))
    for (kind, *_), (rec, _file) in world.records.items():
        if kind == "NPC_":
            found.update(_id(rec, tag) for tag in ("RNAM", "CNAM", "ANAM"))
        elif kind == "FACT":
            found.add(_id(rec, "NAME"))
    found.discard("")
    ordered = sorted(found, key=_bytes)
    if len(ordered) >= NO_FACTION:
        raise DialogueError(
            f"the dialogue names {len(ordered)} things: more than the format has room for"
        )
    return {name: i for i, name in enumerate(ordered)}


def build(world, compile_: Compile | None = None) -> tuple[dict[str, bytes], Report]:
    """The pack's dialogue files for the merged world. compile_ compiles
    results (scripts.compile_results); without it they're left out."""
    report = Report()
    # OpenMW's store has them sorted by their ID: greetings are looked for in that order.
    # Only ASCII letters count as the same in both cases, as the Wii looks them up.
    named = [(d.name, d) for d in world.dialogues.values()]
    ordered = sorted(named, key=lambda kv: _bytes(lower(kv[0])))
    kinds = [topic_type(d) for _id_, d in ordered]
    talked = [d for (_id_, d), kind in zip(ordered, kinds) if kind in TALKED]
    names = _names(world, talked)
    lines = [(_id(i.record, "ONAM"), i.record) for d in talked for i in d.infos]
    results = _Results(world, lines, compile_, report)
    answers, text = _Answers(), _Strings()

    topics, general, asks = bytearray(), bytearray(), bytearray()
    own: dict[str, bytearray] = {}
    own_asks: dict[str, bytearray] = {}
    for number, ((name, dialogue), kind) in enumerate(zip(ordered, kinds)):
        first = len(general) // LINE.size
        answers.begin_topic()
        for order, info in enumerate(dialogue.infos if kind in TALKED else []):
            rec = info.record
            actor = _id(rec, "ONAM")
            into = own.setdefault(actor, bytearray()) if actor else general
            rules_into = own_asks.setdefault(actor, bytearray()) if actor else asks
            rules = conditions(rec)
            answer = answers.add(_raw(rec, "NAME"), results.programs(actor, rec))
            at = len(rules_into) // CONDITION.size
            if at > 0xFFFF:
                raise DialogueError(f"{at} conditions in the dialogue: more than fit the format")
            into += _line(number, order, rec, names, at, len(rules), answer)
            for rule in rules:
                rules_into += _condition(rule, names)
        title = text.add(_bytes(name))
        count = len(general) // LINE.size - first
        topics += TOPIC_ENTRY.pack(title, first, count, kind)

    factions, reactions = bytearray(), bytearray()
    ranks: dict[str, list[bytes]] = {}
    in_order = sorted(
        (names[_id(rec, "NAME")], rec)
        for (k, *_), (rec, _f) in world.records.items()
        if k == "FACT"
    )
    for _index, rec in in_order:
        factions += _faction(rec, names, text, reactions)
        ranks[_id(rec, "NAME")] = [_raw_sub(s) for s in rec.subrecords if s.tag == "RNAM"]

    def display(kind: str, name: str) -> bytes:
        rec = world.get(kind, name) if name else None
        return _raw(rec, "FNAM") if rec is not None else b""

    def strings_of(rec, rank: int) -> tuple[bytes, bytes, bytes]:
        if rec.type != "NPC_":
            return b"", b"", b""
        named = ranks.get(_id(rec, "ANAM"), [])
        title = named[rank] if 0 <= rank < len(named) else b""
        return display("CLAS", _id(rec, "CNAM")), display("RACE", _id(rec, "RNAM")), title

    speakers, index = bytearray(), []
    for (kind, *_), (rec, _file) in world.records.items():
        name = _id(rec, "NAME")
        if kind not in ("NPC_", "CREA") or (kind == "CREA" and name not in own):
            continue
        blob = _speaker(
            world,
            rec,
            names,
            strings_of,
            bytes(own.get(name, b"")),
            bytes(own_asks.get(name, b"")),
        )
        index.append((id_hash(name), len(speakers), len(blob)))
        speakers += blob
    index.sort()

    name_text = b"".join(struct.pack(">I", text.add(_bytes(n))) for n in names)
    sections = {
        "names": (name_text, len(names)),
        "topics": (topics, len(ordered)),
        "lines": (general, len(general) // LINE.size),
        "conditions": (asks, len(asks) // CONDITION.size),
        "factions": (factions, len(in_order)),
        "reactions": (reactions, len(reactions) // REACTION.size),
        "speakers": (b"".join(SPEAKER_INDEX.pack(*e) for e in index), len(index)),
        "text": (text.data, len(text.data)),
    }
    # The 64-bit hashes first, so that they're aligned.
    layout = ("speakers", *(s for s in SECTIONS if s not in ("speakers", "text")), "text")
    at = HEADER.size + SECTION.size * len(SECTIONS)
    offsets, body = {}, bytearray()
    for name in layout:
        body += bytes(-(at + len(body)) % 8)
        offsets[name] = at + len(body)
        body += sections[name][0]
    table = b"".join(SECTION.pack(offsets[name], sections[name][1]) for name in SECTIONS)
    common = HEADER.pack(COMMON_MAGIC, VERSION, 0) + table + bytes(body)

    journals = [(k, dialogue) for (k, dialogue), kind in zip(ordered, kinds) if kind == JOURNAL]
    quests = _quests(journals, report)

    report.topics = sum(kind in TALKED for kind in kinds)
    report.general = sections["lines"][1]
    report.own = sum(len(v) for v in own.values()) // LINE.size
    report.speakers, report.answers = len(index), answers.count
    report.longest_answer = answers.longest
    return {
        COMMON_NAME: common,
        SPEAKERS_NAME: bytes(speakers),
        ANSWERS_NAME: bytes(answers.data),
        QUESTS_NAME: quests,
    }, report

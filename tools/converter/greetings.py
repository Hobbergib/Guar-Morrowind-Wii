"""Who greets the player: whether an actor always has a line in the voice
topic "Hello", whatever the game's state.

OpenMW looks for one with its dialogue filter (apps/openmw/mwdialogue/
filter.cpp) once an actor has noticed the player, and it only greets them if
there is one (Actors::updateGreetingState, DialogueManager::say). Everyone in
the game either always has one or never does, so the Wii needs no more than
that until there are voices.

An actor always has a line if each value of the global Random100, which the
game's own script Main rolls anew every frame, has one that fits its ID, race,
class, faction, rank and sex, and asks for nothing else: nothing about the
player, their cell, the quests, or how well the actor likes them.
"""

from __future__ import annotations

import operator
import struct
from dataclasses import dataclass, replace

from actorstats import NPC_FEMALE, Stats

TOPIC = "hello"
NO_FACTION = "ffff"  # FNAM: for those of no faction (DialInfo::mFactionLess)
CHANCES = range(101)  # Main: "Set Random100 to Random, 101"
COMPARE = {
    "0": operator.eq, "1": operator.ne, "2": operator.gt,
    "3": operator.ge, "4": operator.lt, "5": operator.le,
}  # fmt: skip


def hello(rec) -> int:
    """The record's Hello setting (AIDT)."""
    data = rec.first("AIDT")
    return struct.unpack_from("<H", data.data)[0] if data and len(data.data) >= 2 else 0


def _text(rec, tag: str) -> str:
    return (rec.string(tag) or "").lower()


def _rank(rec) -> int:
    """NPC::getFactionRank: -1 without a faction."""
    data = rec.first("NPDT")
    if not _text(rec, "ANAM") or data is None or len(data.data) < 12:
        return -1
    return struct.unpack_from("<b", data.data, 46 if len(data.data) >= 52 else 4)[0]


@dataclass(frozen=True)
class Line:
    """A response that asks for nothing but what the actor is."""

    race: str  # "": any; and so on
    cls: str
    faction: str
    rank: int  # -1: any
    sex: int  # 0 a man, 1 a woman, -1 either
    chances: frozenset[int]  # the values of Random100 it comes with


def _line(rec) -> Line | None:
    data = rec.first("DATA")
    if data is None or len(data.data) < 11 or _text(rec, "ANAM") or _text(rec, "DNAM"):
        return None
    disposition, rank, sex, player_rank = struct.unpack_from("<ibbb", data.data, 4)
    if disposition > 0 or player_rank != -1:
        return None
    left = set(CHANCES)
    subs = rec.subrecords
    for sub, value in zip(subs, subs[1:] + [None]):
        if sub.tag != "SCVR":
            continue
        rule = sub.data.split(b"\0")[0].decode("cp1252", "replace")
        if rule[1:2] != "2" or rule[5:].lower() != "random100" or rule[4] not in COMPARE:
            return None
        if value is None or value.tag not in ("INTV", "FLTV") or len(value.data) < 4:
            return None
        against = struct.unpack("<i" if value.tag == "INTV" else "<f", value.data[:4])[0]
        left = {x for x in left if COMPARE[rule[4]](x, against)}
    texts = (_text(rec, tag) for tag in ("RNAM", "CNAM", "FNAM"))
    return Line(*texts, rank, sex, frozenset(left))


class Hellos:
    """The merged world's Hello lines that ask only what the actor is."""

    def __init__(self, world):
        self.own: dict[str, list[Line]] = {}  # by the ID of whose they are
        self.anyone: dict[str, list[Line]] = {}  # by race, "" for any
        self.known: dict[tuple, bool] = {}
        dialogue = world.dialogues.get(TOPIC)
        for info in dialogue.infos if dialogue else []:
            line, actor = _line(info.record), _text(info.record, "ONAM")
            if line and line.chances:
                lines, key = (self.own, actor) if actor else (self.anyone, line.race)
                lines.setdefault(key, []).append(line)

    def always(self, rec) -> bool:
        """Whether the actor of an NPC_ or CREA record always has a line
        (Filter::testActor). A creature only has those for its ID, whatever
        else they ask of a person."""
        own = self.own.get(_text(rec, "NAME"), [])
        if rec.type != "NPC_":
            return not set(CHANCES).difference(*(line.chances for line in own))
        race, cls, faction = (_text(rec, tag) for tag in ("RNAM", "CNAM", "ANAM"))
        rank, flags = _rank(rec), rec.first("FLAG")
        said = flags is not None and len(flags.data) >= 4
        sex = 1 if said and flags.data[0] & NPC_FEMALE else 0
        key = (race, cls, faction, rank, sex)
        if not own and key in self.known:
            return self.known[key]
        left = set(CHANCES)
        for line in own + self.anyone.get(race, []) + self.anyone.get("", []):
            if (
                line.race in ("", race)
                and line.cls in ("", cls)
                and line.sex in (-1, sex)
                and line.rank <= rank
                and (not faction if line.faction == NO_FACTION else line.faction in ("", faction))
            ):
                left -= line.chances
        if not own:
            self.known[key] = not left
        return not left

    def add(self, stats: Stats, rec) -> Stats:
        """An actor's stats with how it greets the player."""
        return replace(stats, hello=hello(rec), speaks=self.always(rec))

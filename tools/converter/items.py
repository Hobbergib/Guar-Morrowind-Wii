"""pack/items.bin: the game's items, its random lists of them, and what each
person, creature and container starts with (docs/formats.md, "Items").

OpenMW fills a person's or creature's inventory from its record (NPCO) as
its cell first loads, and a container's as it's first opened, picking one
item from each levelled list (LEVI) by the player's level
(ContainerStore::fill, getLevelledItem). The engine does the same with this
file (game/itemfile.c, world/itemstore.c).

What someone wears is picked here, ahead: npcs.py draws each NPC in clothes
picked by their ID's dice, so a list that can give clothes or armor has
those very picks in its place, and what they carry is what they're seen in.
"""

from __future__ import annotations

import random
import struct
from dataclasses import dataclass

from actorstats import MOST_PICKS, given, item_entries, picks_each
from cells import ACTOR_TYPES
from esm import ENCODING
from farrefs import name_hash as script_hash
from scripts import id_hash

ITEMS_NAME = "pack/items.bin"
MAGIC, VERSION = b"GITM", 1
HEADER = struct.Struct(">4sHH")
SECTION = struct.Struct(">II")  # offset, count
SECTIONS = ("items", "lists", "list_entries", "holders", "holder_entries", "text")
# its ID's hash, its name and its ID in the text, weight, value, its script's
# hash (0: none), what it's kept as, kind, 0
ITEM = struct.Struct(">QIIfiIHBx")
LIST = struct.Struct(">QIHBB")  # its ID's hash, first entry, entries, chance of none, flags
LIST_ENTRY = struct.Struct(">HH")  # an item or a list, from what level on
HOLDER = struct.Struct(">QIHBB")  # its ID's hash, first entry, entries, kind, flags
HOLDER_ENTRY = struct.Struct(">Hh")  # an item or a list, how many (below 0: restocked)
NONE = 0xFFFF  # nothing the engine knows
MOST = 32767  # of an item in one entry; more are in several
MILLION = 1_000_000  # a record gives no more of an item: more is a slip (a mod's 2^31 - 1)

# By kind, in the order of OpenMW's ContainerStore: the subrecord with an
# item's weight and value, and where they are in it.
KINDS = {
    "ALCH": ("ALDT", "<fi"),
    "APPA": ("AADT", "<8xfi"),
    "ARMO": ("AODT", "<4xfi"),
    "BOOK": ("BKDT", "<fi"),
    "CLOT": ("CTDT", "<4xfH"),
    "INGR": ("IRDT", "<fi"),
    "LIGH": ("LHDT", "<fi"),
    "LOCK": ("LKDT", "<fi"),
    "MISC": ("MCDT", "<fi"),
    "PROB": ("PBDT", "<fi"),
    "REPA": ("RIDT", "<fi"),
    "WEAP": ("WPDT", "<fi"),
}
WORN = ("ARMO", "CLOT")
HOLDERS = {"CONT": 0, "CREA": 1, "NPC_": 2}
PLACED_AGAIN = 1  # a holder's flag: the game places more than one
MOST_HOLDERS = 0xFFFF  # world/itemstore.c numbers them in 16 bits
# Coins in the world: in someone's pocket each is one piece (ContainerStore::addImp).
GOLD = "gold_001"
COINS = ("gold_005", "gold_010", "gold_025", "gold_100")


class ItemsError(Exception):
    """The items don't fit the pack's format."""


@dataclass
class Report:
    items: int = 0
    lists: int = 0
    holders: int = 0
    entries: int = 0
    unknown: int = 0  # entries that name nothing one can carry, left out as OpenMW's are


def lists_that_dress(world) -> set[str]:
    """The levelled lists that can give clothes or armor."""
    lists = {k[1]: rec for k, (rec, _f) in world.records.items() if k[0] == "LEVI"}
    inside = {
        name: {s.zstring().lower() for s in rec.subrecords if s.tag == "INAM"}
        for name, rec in lists.items()
    }
    dress = {
        name for name, ids in inside.items() if any(world.get(t, i) for i in ids for t in WORN)
    }
    while True:
        more = {name for name, ids in inside.items() if ids & dress} - dress
        if not more:
            return dress
        dress |= more


def _placed_twice(world) -> set[str]:
    """ESMStore::getRefCount > 1: the IDs more than one placed object has."""
    once: set[str] = set()
    again: set[str] = set()
    for cell in world.cells.values():
        for ref in cell.refs.values():
            if any(s.tag == "DELE" for s in ref.subrecords):
                continue
            name = next((s.zstring().lower() for s in ref.subrecords if s.tag == "NAME"), "")
            (again if name in once else once).add(name)
    return again


def _hash(rec, key: str) -> int:
    """The game's hash of a record's own ID, in which only A to Z are
    lowercased: the load order's key has every letter so."""
    return id_hash(rec.string("NAME") or key)


def _numbers(rec) -> tuple[float, int]:
    """An item's weight and value."""
    tag, form = KINDS[rec.type]
    data = rec.first(tag)
    if data is None or len(data.data) < struct.calcsize(form):
        return 0.0, 0
    weight, value = struct.unpack_from(form, data.data)
    return weight, value


def build(world) -> tuple[bytes, Report]:
    """The file for the merged world."""
    records: dict[str, tuple[int, object]] = {}  # an ID is one thing: the last file's
    for (kind, *key), (rec, file) in world.records.items():
        if (kind in KINDS or kind == "LEVI") and not rec.deleted and key:
            if key[0] not in records or file >= records[key[0]][0]:
                records[key[0]] = (file, rec)
    hashes = {name: _hash(rec, name) for name, (_file, rec) in records.items()}
    alone = {h: name for name, h in hashes.items()}  # the game takes no two of one hash
    ordered = [alone[h] for h in sorted(alone)]
    items = [i for i in ordered if records[i][1].type != "LEVI"]
    lists = [i for i in ordered if records[i][1].type == "LEVI"]
    if len(items) + len(lists) >= NONE:
        raise ItemsError(f"{len(items)} items and {len(lists)} lists: more than the format fits")
    number = {name: i for i, name in enumerate(items + lists)}

    text, places = bytearray(b"\0"), {"": 0}

    def put(words: str) -> int:
        if words not in places:
            places[words] = len(text)
            text.extend(words.encode(ENCODING, "replace") + b"\0")
        return places[words]

    report = Report(len(items), len(lists))
    item_rows = bytearray()
    for name in items:
        rec = records[name][1]
        spelled = rec.string("NAME") or ""
        weight, value = _numbers(rec)
        script = rec.string("SCRI") or ""
        item_rows += ITEM.pack(
            hashes[name],
            put(rec.string("FNAM") or spelled),
            put(spelled),
            weight,
            value,
            script_hash(script) if script else 0,
            number.get(GOLD, number[name]) if name in COINS else number[name],
            list(KINDS).index(rec.type),
        )

    list_rows, list_entries = bytearray(), bytearray()
    for name in lists:
        rec = records[name][1]
        first, chance, flags = len(list_entries) // LIST_ENTRY.size, 0, 0
        entries: list[list[int]] = []
        for sub in rec.subrecords:
            if sub.tag == "DATA" and len(sub.data) >= 4:
                flags = struct.unpack_from("<i", sub.data)[0]
            elif sub.tag == "NNAM" and sub.data:
                chance = sub.data[0]
            elif sub.tag == "INAM":
                entries.append([number.get(sub.zstring().lower(), NONE), 0])
            elif sub.tag == "INTV" and entries and len(sub.data) >= 2:
                entries[-1][1] = struct.unpack_from("<H", sub.data)[0]
        for what, level in entries:
            list_entries += LIST_ENTRY.pack(what, level)
        list_rows += LIST.pack(hashes[name], first, len(entries), chance, flags & 0xFF)

    dress, again = lists_that_dress(world), _placed_twice(world)
    holder_rows: dict[int, bytes] = {}
    holder_entries = bytearray()
    for (kind, *key), (rec, _file) in world.records.items():
        if kind not in HOLDERS or rec.deleted or not key:
            continue
        first, count = len(holder_entries) // HOLDER_ENTRY.size, 0
        dice = random.Random(key[0])  # the same as npcs.py dresses them with
        for entry_id, entry_count in item_entries(rec):
            entry = [(entry_id, entry_count)]
            if kind == "NPC_":
                picked = list(given(world, entry_id, entry_count, dice))
                if entry_id in dress:
                    entry = picked
            for name, many in entry:
                lev = world.get("LEVI", name)
                most = MOST_PICKS if lev is not None and picks_each(lev) else MILLION
                many = max(-most, min(most, many))
                if name not in number:
                    report.unknown += 1
                    continue
                while True:
                    some = max(-MOST, min(MOST, many))
                    holder_entries += HOLDER_ENTRY.pack(number[name], some)
                    many -= some
                    count += 1
                    if not many:
                        break
        flags = PLACED_AGAIN if kind in ACTOR_TYPES and key[0] in again else 0
        holder = _hash(rec, key[0])
        holder_rows[holder] = HOLDER.pack(holder, first, count, HOLDERS[kind], flags)
    if len(holder_rows) > MOST_HOLDERS:
        raise ItemsError(
            f"{len(holder_rows)} people, creatures and containers: more than the format fits"
        )
    report.holders = len(holder_rows)
    report.entries = len(holder_entries) // HOLDER_ENTRY.size

    parts = {
        "items": (bytes(item_rows), len(items)),
        "lists": (bytes(list_rows), len(lists)),
        "list_entries": (bytes(list_entries), len(list_entries) // LIST_ENTRY.size),
        "holders": (b"".join(holder_rows[h] for h in sorted(holder_rows)), len(holder_rows)),
        "holder_entries": (bytes(holder_entries), report.entries),
        "text": (bytes(text), len(text)),
    }
    at = HEADER.size + SECTION.size * len(SECTIONS)
    table, body = b"", bytearray()
    for name in SECTIONS:
        body += bytes(-(at + len(body)) % 8)
        table += SECTION.pack(at + len(body), parts[name][1])
        body += parts[name][0]
    return HEADER.pack(MAGIC, VERSION, 0) + table + bytes(body), report

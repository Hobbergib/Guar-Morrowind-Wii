"""pack/farrefs.bin: the placed objects scripts name, wherever they are, for
explicit references outside the active cells (`"bm_wall"->Disable`).

OpenMW's World::searchPtr looks in the active cells, then in every cell
holding an object with that ID (WorldModel::getPtrByRefId), so a start
script can disable an object a long way off. The Wii has only the active
cells loaded, so the converter lists the objects a script could name: every
placed object whose ID appears in a script's text (as a word or between
quotes), with its cell, where it is, and how it's turned. The engine falls
back to this list (script/farrefs.h).

"GFAR", u16 version 1, u16 0, u32 count, u32 names' size; then per object,
sorted by its ID's hash (cells.name_hash) and then in the load order's
order (by the file that placed it, then its number there; the first is the
one found): u32 hash, u32 its number, u16 its
file, u16 flags (1: an actor, 2: in an interior), 3 f32 position, 3 f32
rotation, f32 scale, u32 its cell's name's offset, u32 its ID's offset, in
the names; then the names, NUL-terminated (docs/formats.md).
"""

from __future__ import annotations

import re
import struct

from cells import ACTOR_TYPES, name_hash, object_kinds
from esm import ENCODING, cell_key

FARREFS_NAME = "pack/farrefs.bin"
MAGIC = b"GFAR"
ENTRY = struct.Struct(">IIHH3f3ffII")
FLAG_ACTOR = 0x0001
FLAG_INTERIOR = 0x0002

_WORD = re.compile(r'"([^"\r\n]*)"|([^\s",;()\[\]=<>!+*/]+)')


def script_texts(world) -> list[bytes]:
    """The scripts' texts: the SCPT records', and the dialogue responses'
    results (INFO BNAM), which OpenMW runs as scripts too."""
    texts = []
    for key, (rec, _file) in world.records.items():
        if key[0] == "SCPT" and not rec.deleted and rec.first("SCTX") is not None:
            texts.append(rec.first("SCTX").data)
    for dialogue in world.dialogues.values():
        for merged in dialogue.infos:
            result = merged.record.first("BNAM")
            if result is not None:
                texts.append(result.data)
    return texts


def script_words(world) -> set[str]:
    """Every word and quoted string in the scripts' text, lowercase: the IDs
    a script could name (and much else, which matches no object)."""
    words: set[str] = set()
    for text in script_texts(world):
        for quoted, bare in _WORD.findall(text.decode(ENCODING, "replace")):
            # id->Function: the bare word ends at the arrow's "-"
            word = (quoted or bare.rstrip("-")).strip().lower()
            if word:
                words.add(word)
            # id.variable, without quotes: the ID ends at the dot
            if bare and "." in word:
                words.add(word.rpartition(".")[0])
    return words


def far_refs(world) -> bytes:
    """pack/farrefs.bin for the merged world (see the module's text)."""
    words = script_words(world)
    kinds = object_kinds(world)
    entries = []
    names = bytearray()
    at: dict[str, int] = {}

    def text(value: str) -> int:
        if value not in at:
            at[value] = len(names)
            names.extend(value.encode(ENCODING, "replace") + b"\0")
        return at[value]

    for cell in world.cells.values():
        key = cell_key(cell.header)
        if key is None:
            continue
        interior = key[1] == "int"
        label = (cell.header.string("NAME") or "") if interior else f"{key[2]},{key[3]}"
        for ref_id, ref in cell.refs.items():
            subs = ref.subrecords
            if any(s.tag == "DELE" for s in subs):
                continue
            spelled = next((s.zstring() for s in subs if s.tag == "NAME"), "")
            obj = spelled.lower()
            if obj not in words or obj == "player":
                continue
            data = next((s.data for s in subs if s.tag == "DATA" and len(s.data) >= 24), None)
            pos_rot = struct.unpack_from("<6f", data) if data else (0.0,) * 6
            xscl = next((s.data for s in subs if s.tag == "XSCL" and len(s.data) >= 4), None)
            scale = struct.unpack_from("<f", xscl)[0] if xscl else 1.0
            flags = (FLAG_ACTOR if kinds.get(obj) in ACTOR_TYPES else 0) | (
                FLAG_INTERIOR if interior else 0
            )
            entries.append(
                (
                    name_hash(spelled),
                    ref_id,  # (file, number): the load order's order
                    ref_id[1],
                    ref_id[0],
                    flags,
                    pos_rot,
                    scale,
                    text(label),
                    text(spelled),
                )
            )
    entries.sort(key=lambda e: (e[0], e[1]))
    body = b"".join(
        ENTRY.pack(h, number, file, flags, *pos_rot, scale, cell_at, id_at)
        for h, _order, number, file, flags, pos_rot, scale, cell_at, id_at in entries
    )
    head = MAGIC + struct.pack(">HHII", 1, 0, len(entries), len(names))
    return head + body + bytes(names)


def read_far_refs(data: bytes) -> list[dict]:
    """The entries, for tests and reports."""
    if data[:4] != MAGIC:
        raise ValueError("not a farrefs.bin")
    _version, _, count, _names_size = struct.unpack_from(">HHII", data, 4)
    names_at = 16 + ENTRY.size * count
    out = []

    def name(offset: int) -> str:
        start = names_at + offset
        return data[start : data.index(b"\0", start)].decode(ENCODING)

    for i in range(count):
        e = ENTRY.unpack_from(data, 16 + ENTRY.size * i)
        out.append(
            {
                "hash": e[0],
                "ref": (e[1], e[2]),
                "flags": e[3],
                "pos": e[4:7],
                "rot": e[7:10],
                "scale": e[10],
                "cell": name(e[11]),
                "id": name(e[12]),
            }
        )
    return out

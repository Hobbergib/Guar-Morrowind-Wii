"""pack/gmst.bin: the game's settings (GMST records), for the engine to look
up by name (include/world/gmst.h; docs/formats.md, "Game settings").

A game has some 1,500 of them: the numbers OpenMW's formulas use, and the
interface's words ("sGoodbye"), so that mods that change them, and
translated games, count on the Wii too.
"""

from __future__ import annotations

import struct

from esm import ENCODING
from farrefs import name_hash

GMST_NAME = "pack/gmst.bin"
MAGIC, VERSION = b"GGMS", 1
HEADER = struct.Struct(">4sHHII")  # 0, how many, the text's size
ENTRY = struct.Struct(">IB3x4s")  # the name's hash, its type (s, i, f), its value


def value_of(rec) -> tuple[str, str | int | float]:
    """A setting's type and value; one without any is empty text."""
    for tag, kind, form in (("INTV", "i", "<i"), ("FLTV", "f", "<f")):
        sub = rec.first(tag)
        if sub is not None and len(sub.data) >= 4:
            return kind, struct.unpack(form, sub.data[:4])[0]
    return "s", rec.string("STRV") or ""


def settings(world) -> bytes:
    """The merged load order's settings, sorted by their names' hashes."""
    text, at = bytearray(b"\0"), {"": 0}
    rows: dict[int, bytes] = {}
    for (kind, *_), (rec, _file) in world.records.items():
        if kind != "GMST" or rec.deleted:
            continue
        type_, value = value_of(rec)
        if type_ == "s":
            if value not in at:
                at[value] = len(text)
                text += value.encode(ENCODING, "replace") + b"\0"
            raw = struct.pack(">I", at[value])
        else:
            raw = struct.pack(">i" if type_ == "i" else ">f", value)
        key = name_hash(rec.string("NAME") or "")
        rows[key] = ENTRY.pack(key, ord(type_), raw)
    text += bytes(-len(text) % 4)
    body = b"".join(rows[key] for key in sorted(rows))
    return HEADER.pack(MAGIC, VERSION, 0, len(rows), len(text)) + body + bytes(text)

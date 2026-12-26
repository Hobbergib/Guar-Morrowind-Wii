"""pack/farparts.bin: the creatures and people scripts send somewhere by name
("someone"->PositionCell), each with their part of their own cell's file.

OpenMW moves an object from its cell's list to another's, with every cell in
memory. The Wii has only the cells round the player, so for those who can be
sent off while theirs isn't loaded it keeps what its file says of them: with
that they come to life where they were sent (world/farparts.h; the same as
scene/cellpart.c writes for those whose cell is loaded). docs/formats.md,
"Far parts".
"""

from __future__ import annotations

import re
import struct
from dataclasses import replace

from cells import NO_LIGHT, CellFile, write_gcl
from esm import ENCODING, Record
from farrefs import script_texts

FARPARTS_NAME = "pack/farparts.bin"
MAGIC, VERSION = b"GFPT", 1
HEADER = struct.Struct(">4sHHI")  # 0, how many
ENTRY = struct.Struct(">IHHhhIII")  # number, file, flags, x, y, its cell's name, part, size
INTERIOR = 1
AWAY_FILE = 1408  # include/world/away.h: room for one

_SENT = re.compile(rb'(?:"([^"\r\n]+)"|([^\s",;()]+?))\s*(?:->|\.)\s*Position(?:Cell)?\b', re.I)


def sent(world) -> set[str]:
    """The IDs, lowercase, that a script or a response's result sends."""
    ids = set()
    for text in script_texts(world):
        for quoted, bare in _SENT.findall(text):
            ids.add((quoted or bare).decode(ENCODING, "replace").strip().lower())
    return ids - {"player"}


def far_parts(world, cell_files: list[CellFile]) -> tuple[bytes, int, list[str]]:
    """The file, how many are in it, and who is too long for it."""
    ids = sent(world)
    names, at, rows, too_long = bytearray(), {}, [], []
    for cf in cell_files:
        for model, placed in cf.models.items():
            for p in placed:
                if not p.actor or p.obj.lower() not in ids:
                    continue
                own = CellFile(
                    "",
                    "",
                    cf.interior,
                    models={model: [replace(p, slots=(NO_LIGHT,) * 8, lights=[])]},
                    scripted=[s for s in cf.scripted if s.ref_id == p.ref_id],
                )
                part = write_gcl(Record("CELL", 0, []), own, None)
                if len(part) > AWAY_FILE:
                    too_long.append(p.obj)
                    continue
                x, y = (0, 0) if cf.interior else map(int, cf.label.split(","))
                name = cf.label if cf.interior else ""
                if name not in at:
                    at[name] = len(names)
                    names += name.encode(ENCODING, "replace") + b"\0"
                file, number = p.ref_id
                rows.append((file, number, INTERIOR if cf.interior else 0, x, y, at[name], part))
    rows.sort(key=lambda r: r[:2])
    names += bytes(-len(names) % 4)
    where = HEADER.size + ENTRY.size * len(rows) + len(names)
    table, parts = b"", b""
    for file, number, flags, x, y, name, part in rows:
        table += ENTRY.pack(number, file, flags, x, y, name, where + len(parts), len(part))
        parts += part + bytes(-len(part) % 4)
    head = HEADER.pack(MAGIC, VERSION, 0, len(rows)) + table
    return head + bytes(names) + parts, len(rows), too_long


def read_far_parts(data: bytes) -> list[dict]:
    """Reads the file back (for tests)."""
    magic, version, _reserved, count = HEADER.unpack_from(data)
    if magic != MAGIC or version != VERSION:
        raise ValueError(f"not a {FARPARTS_NAME} this version reads")
    names = HEADER.size + ENTRY.size * count
    people = []
    for i in range(count):
        entry = ENTRY.unpack_from(data, HEADER.size + ENTRY.size * i)
        number, file, flags, x, y, name, at, size = entry
        end = data.index(b"\0", names + name)
        people.append(
            {
                "ref": (file, number),
                "inside": bool(flags & INTERIOR),
                "at": (x, y),
                "cell": data[names + name : end].decode(ENCODING),
                "part": data[at : at + size],
            }
        )
    return people

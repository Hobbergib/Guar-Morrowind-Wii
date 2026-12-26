"""Reader and writer for Morrowind content files (.esm masters, .esp plugins).

Layout, as documented by the modding community (UESP / OpenMW):

    record:     char[4] type, u32 data_size, u32 unused, u32 flags, data
    data:       a sequence of subrecords
    subrecord:  char[4] tag, u32 size, bytes

The first record is always TES3, the file header. Its HEDR subrecord holds
the format version, author, and description; each master the file depends
on is a MAST (file name) followed by a DATA (the master's size).

Records are kept as raw subrecord lists so they can be written back out
unchanged. Record identity (which records override which) lives in
record_key(); merging lives in loadorder.py.
"""

from __future__ import annotations

import struct
from collections.abc import Iterator
from dataclasses import dataclass, field
from pathlib import Path
from typing import BinaryIO

RECORD_HEADER = struct.Struct("<4sIII")
SUBRECORD_HEADER = struct.Struct("<4sI")
HEDR = struct.Struct("<fI32s256sI")

FLAG_DELETED = 0x0020
FLAG_PERSISTENT = 0x0400
FLAG_BLOCKED = 0x2000

CELL_INTERIOR = 0x01

ENCODING = "cp1252"


class EsmError(Exception):
    pass


@dataclass
class Subrecord:
    tag: str
    data: bytes

    def zstring(self) -> str:
        """Decode as a NUL-terminated (or fixed-width, NUL-padded) string."""
        # Bytes Windows-1252 leaves undefined are other code pages' letters.
        return self.data.split(b"\0", 1)[0].decode(ENCODING, "replace")


@dataclass
class Record:
    type: str
    flags: int = 0
    subrecords: list[Subrecord] = field(default_factory=list)
    unused: int = 0

    def first(self, tag: str) -> Subrecord | None:
        for sub in self.subrecords:
            if sub.tag == tag:
                return sub
        return None

    def string(self, tag: str) -> str | None:
        sub = self.first(tag)
        return sub.zstring() if sub is not None else None

    @property
    def deleted(self) -> bool:
        return bool(self.flags & FLAG_DELETED) or self.first("DELE") is not None

    def data_size(self) -> int:
        return sum(SUBRECORD_HEADER.size + len(s.data) for s in self.subrecords)


@dataclass
class Header:
    version: float = 1.3
    file_flags: int = 0
    author: str = ""
    description: str = ""
    num_records: int = 0
    masters: list[tuple[str, int]] = field(default_factory=list)  # (file name, size)


def parse_subrecords(data: bytes, where: str) -> list[Subrecord]:
    subs = []
    pos = 0
    while pos < len(data):
        if pos + SUBRECORD_HEADER.size > len(data):
            raise EsmError(f"{where}: truncated subrecord header")
        tag, size = SUBRECORD_HEADER.unpack_from(data, pos)
        pos += SUBRECORD_HEADER.size
        if pos + size > len(data):
            raise EsmError(f"{where}: subrecord {tag!r} runs past the end of its record")
        subs.append(Subrecord(tag.decode("ascii", "replace"), data[pos : pos + size]))
        pos += size
    return subs


def iter_records(f: BinaryIO, name: str = "<stream>") -> Iterator[Record]:
    offset = 0
    while True:
        raw = f.read(RECORD_HEADER.size)
        if not raw:
            return
        if len(raw) != RECORD_HEADER.size:
            raise EsmError(f"{name}: truncated record header at offset {offset}")
        rtype, size, unused, flags = RECORD_HEADER.unpack(raw)
        data = f.read(size)
        if len(data) != size:
            raise EsmError(f"{name}: truncated record at offset {offset}")
        type_str = rtype.decode("ascii", "replace")
        subs = parse_subrecords(data, f"{name}: {type_str} at offset {offset}")
        yield Record(type_str, flags, subs, unused)
        offset += RECORD_HEADER.size + size


def parse_header(rec: Record, name: str) -> Header:
    if rec.type != "TES3":
        raise EsmError(f"{name}: not a Morrowind content file (starts with {rec.type!r})")
    hedr = rec.first("HEDR")
    if hedr is None or len(hedr.data) < HEDR.size:
        raise EsmError(f"{name}: missing or short HEDR")
    version, file_flags, author, desc, num = HEDR.unpack_from(hedr.data)
    header = Header(
        version=version,
        file_flags=file_flags,
        author=author.split(b"\0", 1)[0].decode(ENCODING),
        description=desc.split(b"\0", 1)[0].decode(ENCODING),
        num_records=num,
    )
    subs = rec.subrecords
    for i, sub in enumerate(subs):
        if sub.tag == "MAST":
            size = 0
            if i + 1 < len(subs) and subs[i + 1].tag == "DATA" and len(subs[i + 1].data) >= 8:
                size = struct.unpack_from("<Q", subs[i + 1].data)[0]
            header.masters.append((sub.zstring(), size))
    return header


@dataclass
class ContentFile:
    """One loaded .esm/.esp: its header and every record after it, in order."""

    path: Path
    header: Header
    records: list[Record]

    @property
    def name(self) -> str:
        return self.path.name

    @classmethod
    def load(cls, path: str | Path) -> ContentFile:
        path = Path(path)
        with path.open("rb") as f:
            records = iter_records(f, path.name)
            try:
                first = next(records)
            except StopIteration:
                raise EsmError(f"{path.name}: empty file") from None
            header = parse_header(first, path.name)
            return cls(path, header, list(records))


# --------------------------------------------------------------------------
# Record identity
# --------------------------------------------------------------------------

# Records identified by an index number rather than a name.
INDEXED_TYPES = {"SKIL", "MGEF"}


def record_key(rec: Record) -> tuple | None:
    """What makes two records "the same record" for overriding purposes.

    IDs are case-insensitive in Morrowind, so string keys are lowercased.
    Returns None for records that can't be keyed (malformed input).
    INFO records are keyed by their own ID but only make sense inside their
    DIAL; loadorder.py handles that grouping.
    """
    t = rec.type
    if t in INDEXED_TYPES:
        sub = rec.first("INDX")
        if sub is None or len(sub.data) < 4:
            return None
        return (t, struct.unpack_from("<i", sub.data)[0])
    if t == "SCPT":
        sub = rec.first("SCHD")
        return (t, sub.zstring().lower()) if sub is not None else None
    if t == "INFO":
        name = rec.string("INAM")
        return (t, name.lower()) if name is not None else None
    if t == "CELL":
        return cell_key(rec)
    if t == "LAND":
        sub = rec.first("INTV")
        if sub is None or len(sub.data) < 8:
            return None
        return (t, *struct.unpack_from("<ii", sub.data))
    if t == "PGRD":
        sub = rec.first("DATA")
        name = (rec.string("NAME") or "").lower()
        if sub is None or len(sub.data) < 8:
            return None
        x, y = struct.unpack_from("<ii", sub.data)
        # Exterior pathgrids are found by grid position, interior ones by
        # cell name. Interiors report (0, 0), which is also a real exterior
        # cell; the name keeps those two apart.
        return (t, "int", name) if (x, y) == (0, 0) else (t, "ext", x, y)
    name = rec.string("NAME")
    return (t, name.lower()) if name is not None else None


def cell_key(rec: Record) -> tuple | None:
    data = rec.first("DATA")
    if data is None or len(data.data) < 12:
        return None
    flags, x, y = struct.unpack_from("<Iii", data.data)
    if flags & CELL_INTERIOR:
        return ("CELL", "int", (rec.string("NAME") or "").lower())
    return ("CELL", "ext", x, y)


# --------------------------------------------------------------------------
# Writing
# --------------------------------------------------------------------------


def zstring(s: str) -> bytes:
    return s.encode(ENCODING) + b"\0"


def make_header_record(header: Header, num_records: int) -> Record:
    hedr = HEDR.pack(
        header.version,
        header.file_flags,
        header.author.encode(ENCODING)[:31],
        header.description.encode(ENCODING)[:255],
        num_records,
    )
    subs = [Subrecord("HEDR", hedr)]
    for master, size in header.masters:
        subs.append(Subrecord("MAST", zstring(master)))
        subs.append(Subrecord("DATA", struct.pack("<Q", size)))
    return Record("TES3", 0, subs)


def write_record(f: BinaryIO, rec: Record) -> None:
    f.write(RECORD_HEADER.pack(rec.type.encode("ascii"), rec.data_size(), rec.unused, rec.flags))
    for sub in rec.subrecords:
        f.write(SUBRECORD_HEADER.pack(sub.tag.encode("ascii"), len(sub.data)))
        f.write(sub.data)


def write_content_file(path: str | Path, header: Header, records: list[Record]) -> None:
    with Path(path).open("wb") as f:
        write_record(f, make_header_record(header, len(records)))
        for rec in records:
            write_record(f, rec)

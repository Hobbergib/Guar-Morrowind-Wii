"""Reader for Morrowind-era BSA archives (version 0x100).

Layout, as documented by the modding community (UESP / OpenMW):

    header (12 bytes):   u32 version (0x100), u32 hash_offset, u32 file_count
    file records:        file_count x (u32 size, u32 offset)
    name offsets:        file_count x u32, into the names block
    names block:         NUL-terminated file names
    hash table:          file_count x u64, at 12 + hash_offset
    file data:           starts at 12 + hash_offset + 8 * file_count

Record offsets are relative to the start of the file data. The hash table
is skipped because lookups here are done by name.
"""

from __future__ import annotations

import struct
from collections.abc import Iterator
from dataclasses import dataclass
from pathlib import Path
from typing import BinaryIO

BSA_VERSION = 0x100
HEADER = struct.Struct("<III")


class BsaError(Exception):
    pass


@dataclass(frozen=True)
class BsaEntry:
    name: str  # normalized: lowercase, backslash separators
    size: int
    offset: int  # relative to the start of the data section


def normalize_name(name: str) -> str:
    return name.replace("/", "\\").lower()


class BsaArchive:
    def __init__(self, path: str | Path):
        self.path = Path(path)
        self._entries: list[BsaEntry] = []
        self._by_name: dict[str, BsaEntry] = {}
        self._data_start = 0
        with self.path.open("rb") as f:
            self._read_index(f)

    def _read_index(self, f: BinaryIO) -> None:
        raw = f.read(HEADER.size)
        if len(raw) != HEADER.size:
            raise BsaError(f"{self.path}: file too short for a BSA header")

        version, hash_offset, count = HEADER.unpack(raw)
        if version != BSA_VERSION:
            raise BsaError(
                f"{self.path}: unsupported BSA version 0x{version:x} "
                f"(expected 0x{BSA_VERSION:x}, the Morrowind format)"
            )

        names_size = hash_offset - 12 * count
        if names_size < 0:
            raise BsaError(f"{self.path}: corrupt header (hash offset too small)")

        records = struct.unpack(f"<{2 * count}I", f.read(8 * count))
        name_offsets = struct.unpack(f"<{count}I", f.read(4 * count))
        names_blob = f.read(names_size)

        self._data_start = HEADER.size + hash_offset + 8 * count

        for i in range(count):
            size, offset = records[2 * i], records[2 * i + 1]
            start = name_offsets[i]
            end = names_blob.find(b"\0", start)
            if end < 0:
                raise BsaError(f"{self.path}: unterminated file name at entry {i}")
            name = normalize_name(names_blob[start:end].decode("cp1252"))
            entry = BsaEntry(name=name, size=size, offset=offset)
            self._entries.append(entry)
            self._by_name[name] = entry

    def __len__(self) -> int:
        return len(self._entries)

    def __iter__(self) -> Iterator[BsaEntry]:
        return iter(self._entries)

    def find(self, name: str) -> BsaEntry | None:
        return self._by_name.get(normalize_name(name))

    def read(self, entry_or_name: BsaEntry | str) -> bytes:
        entry = entry_or_name if isinstance(entry_or_name, BsaEntry) else self.find(entry_or_name)
        if entry is None:
            raise KeyError(entry_or_name)
        with self.path.open("rb") as f:
            f.seek(self._data_start + entry.offset)
            data = f.read(entry.size)
        if len(data) != entry.size:
            raise BsaError(f"{self.path}: truncated data for {entry.name}")
        return data


def write_bsa(path: str | Path, files: dict[str, bytes]) -> None:
    """Write a minimal BSA. Only used by the tests; hashes are left as zero."""
    names = [normalize_name(n) for n in files]
    blobs = list(files.values())
    count = len(names)

    names_blob = b""
    name_offsets = []
    for n in names:
        name_offsets.append(len(names_blob))
        names_blob += n.encode("cp1252") + b"\0"

    records = []
    data = b""
    for blob in blobs:
        records += [len(blob), len(data)]
        data += blob

    hash_offset = 12 * count + len(names_blob)
    with Path(path).open("wb") as f:
        f.write(HEADER.pack(BSA_VERSION, hash_offset, count))
        f.write(struct.pack(f"<{2 * count}I", *records))
        f.write(struct.pack(f"<{count}I", *name_offsets))
        f.write(names_blob)
        f.write(b"\0" * 8 * count)
        f.write(data)

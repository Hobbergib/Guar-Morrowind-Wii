"""Guar's pack file (.pak): every converted file in one file (docs/formats.md).

FAT directory lookups and many small reads are slow on the Wii's SD card and
USB drives, so the converter writes everything into one pack with an index
at the front. The engine reads the header and index once, at start-up, and
then finds any file with a binary search and reads it with one seek.

* Files are named like paths in the data folder: "meshes/o/barrel.gmd",
  "textures/tx_wood.gtx". Names are case-insensitive with / separators.
* The index holds a 64-bit FNV-1a hash of each name, sorted, so the engine
  needs no strings to find a file. The names are stored too, after the
  index, for listing and debugging.
* Each file's data starts on a 32-byte boundary, which GX needs for
  textures and display lists.
* "pack/info.txt" says what built the pack (profile, content files,
  converter version). "pack/models.txt" lists the models, for the viewer.

A pack is written to "<name>.tmp" and renamed into place only when it's
complete, so a failed build never leaves a half-written pack behind.
"""

from __future__ import annotations

import os
import struct
from dataclasses import dataclass
from pathlib import Path

PAK_MAGIC = b"GPAK"
PAK_VERSION = 1
# magic, version, reserved, file count, index offset, names offset, names
# size, data offset, 4 reserved bytes
PAK_HEADER = struct.Struct(">4sHHIIIII4x")
HEADER_SIZE = PAK_HEADER.size  # 32
INDEX_ENTRY = struct.Struct(">QII")  # hash, offset, size: 16 bytes
ALIGN = 32
# The Wii's fseek and ftell take a 32-bit signed offset.
MAX_SIZE = 0x7FFFFFFF

INFO_NAME = "pack/info.txt"
MODELS_NAME = "pack/models.txt"

_FNV_OFFSET = 0xCBF29CE484222325
_FNV_PRIME = 0x100000001B3


class PackError(Exception):
    pass


_ASCII_LOWER = str.maketrans("ABCDEFGHIJKLMNOPQRSTUVWXYZ", "abcdefghijklmnopqrstuvwxyz")


def normalize(name: str) -> str:
    """Lowercase (ASCII letters only, like the engine) with / separators."""
    return name.replace("\\", "/").translate(_ASCII_LOWER).lstrip("/")


def name_hash(name: str) -> int:
    """64-bit FNV-1a of the normalized name's bytes (the engine's
    core/pack.c computes the same)."""
    h = _FNV_OFFSET
    for byte in normalize(name).encode("latin-1"):
        h ^= byte
        h = (h * _FNV_PRIME) & 0xFFFFFFFFFFFFFFFF
    return h


@dataclass
class PackEntry:
    name: str
    hash: int
    offset: int
    size: int


class PackWriter:
    """Collects files, then writes the pack in one go."""

    def __init__(self) -> None:
        self.files: dict[str, bytes] = {}

    def add(self, name: str, data: bytes) -> None:
        key = normalize(name)
        if key in self.files:
            raise PackError(f"{name} is in the pack twice")
        self.files[key] = data

    def replace(self, name: str, data: bytes) -> None:
        """A file already added, with other contents."""
        key = normalize(name)
        if key not in self.files:
            raise PackError(f"{name} isn't in the pack")
        self.files[key] = data

    def write(self, path: str | Path) -> list[PackEntry]:
        path = Path(path)
        names = sorted(self.files, key=name_hash)
        hashes = [name_hash(n) for n in names]
        for a, b, ha, hb in zip(names, names[1:], hashes, hashes[1:]):
            if ha == hb:
                raise PackError(f"{a} and {b} have the same hash; rename one")

        index_size = INDEX_ENTRY.size * len(names)
        names_blob = b"".join(n.encode("latin-1") + b"\0" for n in names)
        names_offset = HEADER_SIZE + index_size
        data_offset = _align(names_offset + len(names_blob))

        entries = []
        offset = data_offset
        for name, h in zip(names, hashes):
            size = len(self.files[name])
            entries.append(PackEntry(name, h, offset, size))
            offset = _align(offset + size)
        if offset > MAX_SIZE:
            raise PackError(f"pack would be {offset} bytes; the limit is 2 GB")

        tmp = path.with_name(path.name + ".tmp")
        path.parent.mkdir(parents=True, exist_ok=True)
        try:
            with open(tmp, "wb") as f:
                header = PAK_HEADER.pack(
                    PAK_MAGIC,
                    PAK_VERSION,
                    0,
                    len(names),
                    HEADER_SIZE,
                    names_offset,
                    len(names_blob),
                    data_offset,
                )
                f.write(header)
                for e in entries:
                    f.write(INDEX_ENTRY.pack(e.hash, e.offset, e.size))
                f.write(names_blob)
                f.write(bytes(data_offset - f.tell()))
                for e in entries:
                    f.write(self.files[e.name])
                    f.write(bytes(_align(f.tell()) - f.tell()))
            os.replace(tmp, path)
        except BaseException:
            tmp.unlink(missing_ok=True)
            raise
        return entries


def _align(n: int) -> int:
    return (n + ALIGN - 1) & ~(ALIGN - 1)


class PackReader:
    """Reads a pack (for checks and tests; the engine has its own reader)."""

    def __init__(self, path: str | Path) -> None:
        self.path = Path(path)
        data = self.path.read_bytes()
        if len(data) < HEADER_SIZE or data[:4] != PAK_MAGIC:
            raise PackError(f"{path}: not a Guar pack")
        fields = PAK_HEADER.unpack_from(data)
        _magic, version, _reserved, count, index_offset, names_offset, names_size, _data = fields
        if version != PAK_VERSION:
            raise PackError(f"{path}: pack version {version}; rebuild it")
        names = data[names_offset : names_offset + names_size].split(b"\0")[:count]
        self.entries = []
        for i in range(count):
            h, offset, size = INDEX_ENTRY.unpack_from(data, index_offset + i * INDEX_ENTRY.size)
            self.entries.append(PackEntry(names[i].decode("latin-1"), h, offset, size))
        self._data = data
        self._by_hash = {e.hash: e for e in self.entries}

    def find(self, name: str) -> PackEntry | None:
        return self._by_hash.get(name_hash(name))

    def read(self, name: str) -> bytes:
        entry = self.find(name)
        if entry is None:
            raise KeyError(name)
        return self._data[entry.offset : entry.offset + entry.size]

"""Virtual file system over data directories and BSA archives.

Mods ship meshes, textures, and sounds as loose files or in their own BSAs,
replacing the game's. Resolution follows the original engine and OpenMW:

* Loose files beat anything in an archive.
* Among loose files, later data directories win.
* Among archives, later archives win.

Names are case-insensitive with either slash, like in the game.
"""

from __future__ import annotations

import os
from dataclasses import dataclass
from pathlib import Path

from bsa import BsaArchive, normalize_name


@dataclass(frozen=True)
class VfsSource:
    kind: str    # "dir" or "bsa"
    path: Path   # the loose file, or the archive that holds it


class Vfs:
    def __init__(self) -> None:
        self._archives: list[BsaArchive] = []
        self._loose: dict[str, Path] = {}
        self._packed: dict[str, BsaArchive] = {}

    def add_archive(self, path: str | Path) -> None:
        archive = BsaArchive(path)
        self._archives.append(archive)
        for entry in archive:
            self._packed[entry.name] = archive

    def add_dir(self, root: str | Path) -> None:
        root = Path(root)
        for dirpath, _dirs, files in os.walk(root):
            for fname in files:
                full = Path(dirpath) / fname
                rel = full.relative_to(root).as_posix()
                self._loose[normalize_name(rel)] = full

    def find(self, name: str) -> VfsSource | None:
        key = normalize_name(name)
        if key in self._loose:
            return VfsSource("dir", self._loose[key])
        if key in self._packed:
            return VfsSource("bsa", self._packed[key].path)
        return None

    def read(self, name: str) -> bytes:
        key = normalize_name(name)
        if key in self._loose:
            return self._loose[key].read_bytes()
        if key in self._packed:
            return self._packed[key].read(key)
        raise KeyError(name)

    def names(self) -> list[str]:
        return sorted(set(self._packed) | set(self._loose))

    def __contains__(self, name: str) -> bool:
        return self.find(name) is not None

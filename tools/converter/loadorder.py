"""Applies a load order of content files (masters, then plugins) the way
Morrowind does, producing one merged view of the game world.

The Wii never sees individual plugins. The converter merges the player's
load order here and bakes the result, so plugins cost nothing at runtime.
Changing the load order means re-running the converter.

Rules, following the original engine and OpenMW:

* Most records: the last file to define a record (same type and ID) wins
  outright. A record flagged as deleted removes it.
* CELL: the cell's own fields come from the last file that touched it, but
  its references (placed objects) merge one by one. A reference is identified
  by the file that created it plus its number in that file, so a plugin can
  move or delete a single chair in Balmora without touching anything else,
  and two plugins that each add a chair both get their chair.
* DIAL/INFO: responses (INFO) belong to the topic (DIAL) before them in the
  file and are ordered by "previous response" links (PNAM). Plugins insert,
  replace, and delete individual responses, so dialogue from many plugins
  interleaves correctly.

Known gaps, to handle when the cell packer needs them:

* Moved references (MVRF) are kept and counted, but not yet relocated to
  their destination cell.
* Leveled lists use plain last-wins, like the original engine. Merging them
  (as tes3merge does) could be added as an option.
"""

from __future__ import annotations

import struct
from collections import defaultdict
from dataclasses import dataclass, field

from esm import (
    ContentFile,
    EsmError,
    Header,
    Record,
    Subrecord,
    cell_key,
    record_key,
    zstring,
)

# Subrecords that start a reference inside a CELL record.
REF_START = "FRMR"
MOVED_REF = "MVRF"
MOVED_TARGET_TAGS = {"CNAM", "CNDT"}  # only when directly after MVRF


class LoadOrderError(Exception):
    pass


RefId = tuple[int, int]  # (index of the file that created it, number within that file)


@dataclass
class MergedRef:
    subrecords: list[Subrecord]  # FRMR onward (plus any MVRF prefix)
    source: int  # load order index of the file that last changed it

    @property
    def moved(self) -> bool:
        return any(s.tag == MOVED_REF for s in self.subrecords)


@dataclass
class MergedCell:
    header: Record  # the CELL record without its references
    source: int
    refs: dict[RefId, MergedRef] = field(default_factory=dict)


@dataclass
class MergedInfo:
    record: Record
    source: int

    @property
    def id(self) -> str:
        return (self.record.string("INAM") or "").lower()


@dataclass
class MergedDialogue:
    record: Record
    source: int
    infos: list[MergedInfo] = field(default_factory=list)
    name: str = ""  # as the first file spells it, which OpenMW shows

    def __post_init__(self):
        self.name = self.name or self.record.string("NAME") or ""

    def index_of(self, info_id: str) -> int:
        for i, info in enumerate(self.infos):
            if info.id == info_id:
                return i
        return -1


@dataclass
class FileStats:
    records: int = 0
    added: int = 0
    overridden: int = 0
    deleted: int = 0
    refs_added: int = 0
    refs_changed: int = 0
    refs_deleted: int = 0
    infos_added: int = 0
    infos_changed: int = 0
    infos_deleted: int = 0
    skipped: int = 0  # malformed or orphaned records


@dataclass
class MergedWorld:
    files: list[ContentFile] = field(default_factory=list)
    records: dict[tuple, tuple[Record, int]] = field(default_factory=dict)
    cells: dict[tuple, MergedCell] = field(default_factory=dict)
    dialogues: dict[str, MergedDialogue] = field(default_factory=dict)
    stats: list[FileStats] = field(default_factory=list)
    history: dict[tuple, list[int]] = field(default_factory=lambda: defaultdict(list))
    warnings: list[str] = field(default_factory=list)

    # ---- queries -------------------------------------------------------

    def get(self, rtype: str, rid: str | int) -> Record | None:
        key = (rtype, rid.lower() if isinstance(rid, str) else rid)
        entry = self.records.get(key)
        return entry[0] if entry else None

    def conflicts(self) -> list[tuple[tuple, list[int]]]:
        """Records changed by two or more files after the one that created
        them: the places where load order decides what the player sees.
        Each entry lists the distinct files involved, in load order."""
        out = []
        for key, sources in self.history.items():
            files = sorted(set(sources))
            if len(files) >= 3:
                out.append((key, files))
        out.sort(key=lambda kv: (-len(kv[1]), str(kv[0])))
        return out

    def type_counts(self) -> dict[str, int]:
        counts: dict[str, int] = defaultdict(int)
        for key in self.records:
            counts[key[0]] += 1
        counts["CELL"] = len(self.cells)
        counts["DIAL"] = len(self.dialogues)
        counts["INFO"] = sum(len(d.infos) for d in self.dialogues.values())
        return dict(counts)

    def moved_ref_count(self) -> int:
        return sum(1 for c in self.cells.values() for r in c.refs.values() if r.moved)


# --------------------------------------------------------------------------
# Merging
# --------------------------------------------------------------------------


def merge(files: list[ContentFile], allow_missing_masters: bool = False) -> MergedWorld:
    world = MergedWorld()
    index_by_name: dict[str, int] = {}

    for index, cf in enumerate(files):
        master_indices = resolve_masters(cf, index_by_name, allow_missing_masters, world)
        world.files.append(cf)
        world.stats.append(FileStats())
        index_by_name[cf.name.lower()] = index
        _merge_file(world, index, cf, master_indices)

    for dial in world.dialogues.values():
        dial.infos = [info for info in dial.infos if not info.record.deleted]
    return world


def resolve_masters(
    cf: ContentFile, loaded: dict[str, int], allow_missing: bool, world: MergedWorld
) -> list[int | None]:
    """Maps the file's own master list onto load order positions."""
    out: list[int | None] = []
    for master, _size in cf.header.masters:
        idx = loaded.get(master.lower())
        if idx is None:
            msg = f"{cf.name} needs {master}, which is not loaded before it"
            if not allow_missing:
                raise LoadOrderError(msg)
            world.warnings.append(msg)
        out.append(idx)
    return out


def _merge_file(world: MergedWorld, index: int, cf: ContentFile, masters: list[int | None]) -> None:
    stats = world.stats[index]
    current_dial: MergedDialogue | None = None
    current_dial_id: str | None = None

    for rec in cf.records:
        stats.records += 1

        if rec.type == "DIAL":
            current_dial_id = (rec.string("NAME") or "").lower()
            current_dial = _merge_dial(world, index, rec, current_dial_id, stats)
            continue

        if rec.type == "INFO":
            if current_dial is None:
                stats.skipped += 1
                world.warnings.append(
                    f"{cf.name}: response {rec.string('INAM')!r} has no topic "
                    f"({current_dial_id!r} missing or deleted)"
                )
                continue
            _merge_info(world, index, current_dial, rec, stats)
            continue

        current_dial = None
        current_dial_id = None

        if rec.type == "CELL":
            _merge_cell(world, index, cf, rec, masters, stats)
            continue

        key = record_key(rec)
        if key is None:
            stats.skipped += 1
            world.warnings.append(f"{cf.name}: skipped a {rec.type} record with no ID")
            continue
        _merge_simple(world, index, key, rec, stats)


def _merge_simple(
    world: MergedWorld, index: int, key: tuple, rec: Record, stats: FileStats
) -> None:
    exists = key in world.records
    world.history[key].append(index)
    if rec.deleted:
        if exists:
            del world.records[key]
        stats.deleted += 1
        return
    world.records[key] = (rec, index)
    if exists:
        stats.overridden += 1
    else:
        stats.added += 1


# ---- dialogue -----------------------------------------------------------


def _merge_dial(
    world: MergedWorld, index: int, rec: Record, dial_id: str, stats: FileStats
) -> MergedDialogue | None:
    key = ("DIAL", dial_id)
    world.history[key].append(index)
    existing = world.dialogues.get(dial_id)

    if rec.deleted:
        if existing is not None:
            del world.dialogues[dial_id]
        stats.deleted += 1
        return None

    if existing is not None:
        existing.record = rec
        existing.source = index
        stats.overridden += 1
        return existing

    dial = MergedDialogue(rec, index)
    world.dialogues[dial_id] = dial
    stats.added += 1
    return dial


def _merge_info(
    world: MergedWorld, index: int, dial: MergedDialogue, rec: Record, stats: FileStats
) -> None:
    info_id = (rec.string("INAM") or "").lower()
    prev_id = (rec.string("PNAM") or "").lower()
    # Response IDs are only unique within their topic: Morrowind.esm itself
    # reuses some IDs across topics.
    topic = (dial.record.string("NAME") or "").lower()
    world.history[("INFO", topic, info_id)].append(index)
    pos = dial.index_of(info_id)

    # A deleted one keeps its place until every file is in, for responses that
    # come after it by its name (OpenMW's InfoOrder).
    if rec.deleted:
        stats.infos_deleted += 1
    elif pos >= 0:
        stats.infos_changed += 1
    else:
        stats.infos_added += 1

    info = MergedInfo(rec, index)
    if pos >= 0:
        # Compare with the link the response already had, not with whatever
        # sits before it now: another plugin may have inserted a response
        # in between, and that shouldn't make this edit move anything.
        old_prev = (dial.infos[pos].record.string("PNAM") or "").lower()
        if old_prev == prev_id:
            dial.infos[pos] = info
            return
        del dial.infos[pos]

    if prev_id == "":
        dial.infos.insert(0, info)
        return
    prev_pos = dial.index_of(prev_id)
    if prev_pos >= 0:
        dial.infos.insert(prev_pos + 1, info)
    else:
        dial.infos.append(info)


# ---- cells --------------------------------------------------------------


def split_cell(rec: Record) -> tuple[list[Subrecord], list[list[Subrecord]]]:
    """Splits a CELL record into its own fields and its references.

    Each reference group starts at FRMR. A moved reference is written as
    MVRF followed by CNAM (interior target) or CNDT (exterior target) just
    before its FRMR; those belong to the group that follows.
    """
    header: list[Subrecord] = []
    refs: list[list[Subrecord]] = []
    prefix: list[Subrecord] = []
    current: list[Subrecord] | None = None

    for sub in rec.subrecords:
        if sub.tag == MOVED_REF:
            prefix = [sub]
            current = None
        elif prefix and current is None and sub.tag in MOVED_TARGET_TAGS:
            prefix.append(sub)
        elif sub.tag == REF_START:
            current = prefix + [sub]
            prefix = []
            refs.append(current)
        elif prefix and current is None:
            # MVRF with no FRMR after it: keep it as a reference of its own.
            current = prefix + [sub]
            prefix = []
            refs.append(current)
        elif current is not None:
            current.append(sub)
        else:
            header.append(sub)

    if prefix:
        refs.append(prefix)
    return header, refs


def _ref_id(group: list[Subrecord], index: int, masters: list[int | None]) -> RefId | None:
    """Global identity of a reference: (creating file, number in that file).

    The top byte of FRMR says which of this file's masters created the
    reference (1-based); 0 means this file created it. Like OpenMW
    (components/esm3/loadcell.cpp, adjustRefNum), an out-of-range master
    number is treated as this file's own addition.
    """
    sub = next((s for s in group if s.tag in (REF_START, MOVED_REF)), None)
    if sub is None or len(sub.data) < 4:
        return None
    raw = struct.unpack_from("<I", sub.data)[0]
    local, number = raw >> 24, raw & 0x00FFFFFF
    if local == 0 or local > len(masters):
        return (index, number)
    if masters[local - 1] is None:  # the master isn't loaded (--allow-missing-masters)
        return None
    return (masters[local - 1], number)


def _merge_cell(
    world: MergedWorld,
    index: int,
    cf: ContentFile,
    rec: Record,
    masters: list[int | None],
    stats: FileStats,
) -> None:
    key = cell_key(rec)
    if key is None:
        stats.skipped += 1
        world.warnings.append(f"{cf.name}: skipped a CELL record without DATA")
        return
    world.history[key].append(index)

    header_subs, groups = split_cell(rec)
    header = Record("CELL", rec.flags, header_subs, rec.unused)
    cell = world.cells.get(key)

    if header.deleted:
        if cell is not None:
            del world.cells[key]
        stats.deleted += 1
        return

    if cell is None:
        cell = MergedCell(header, index)
        world.cells[key] = cell
        stats.added += 1
    else:
        cell.header = header
        cell.source = index
        stats.overridden += 1

    for group in groups:
        ref_id = _ref_id(group, index, masters)
        if ref_id is None:
            stats.skipped += 1
            world.warnings.append(f"{cf.name}: unreadable reference in cell {key}")
            continue
        deleted = any(s.tag == "DELE" for s in group)
        if deleted:
            if cell.refs.pop(ref_id, None) is not None:
                stats.refs_deleted += 1
            continue
        if ref_id in cell.refs:
            stats.refs_changed += 1
        else:
            stats.refs_added += 1
        cell.refs[ref_id] = MergedRef(group, index)


# --------------------------------------------------------------------------
# Flattening back to a single content file (for inspection and diffing)
# --------------------------------------------------------------------------


def flatten(world: MergedWorld) -> tuple[Header, list[Record]]:
    """Builds one standalone .esp-style record list from a merged world.

    References are renumbered 1..N and responses get fresh previous/next
    links; everything else is written as the winning file had it. This is
    meant for checking merges in other tools, not for playing.
    """
    header = Header(
        author="guarconv",
        description="Merged load order: " + ", ".join(cf.name for cf in world.files),
        file_flags=1,
    )
    out: list[Record] = []

    for rec, _src in world.records.values():
        out.append(rec)

    next_ref = 1
    for cell in world.cells.values():
        subs = list(cell.header.subrecords)
        for ref in cell.refs.values():
            for sub in ref.subrecords:
                if sub.tag in (REF_START, MOVED_REF):
                    sub = Subrecord(sub.tag, struct.pack("<I", next_ref))
                subs.append(sub)
            next_ref += 1
        out.append(Record("CELL", cell.header.flags, subs, cell.header.unused))

    for dial in world.dialogues.values():
        out.append(dial.record)
        infos = dial.infos
        for i, info in enumerate(infos):
            prev_id = infos[i - 1].record.string("INAM") if i > 0 else ""
            next_id = infos[i + 1].record.string("INAM") if i + 1 < len(infos) else ""
            subs = []
            for sub in info.record.subrecords:
                if sub.tag == "PNAM":
                    sub = Subrecord("PNAM", zstring(prev_id))
                elif sub.tag == "NNAM":
                    sub = Subrecord("NNAM", zstring(next_id))
                subs.append(sub)
            out.append(Record("INFO", info.record.flags, subs, info.record.unused))

    header.num_records = len(out)
    return header, out


__all__ = [
    "EsmError",
    "LoadOrderError",
    "MergedWorld",
    "flatten",
    "merge",
    "split_cell",
]

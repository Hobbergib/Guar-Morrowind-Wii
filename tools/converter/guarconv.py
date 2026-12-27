#!/usr/bin/env python3
"""guarconv - offline converter from Morrowind data to Guar's Wii formats.

It finds the Morrowind install by itself (or takes --data), and uses only
the official content unless a profile names extra files (see profiles.py).
With no arguments it's Guar's setup (install): it asks which SD card or
USB drive to use and puts Guar and the converted game on it. The other
commands convert and inspect the game's files one step at a time.

Examples:
    python tools/converter/guarconv.py
    python tools/converter/guarconv.py install --drive /run/media/$USER/WII
    python tools/converter/guarconv.py data find
    python tools/converter/guarconv.py profile show
    python tools/converter/guarconv.py bsa list "Data Files/Morrowind.bsa" --ext .nif
    python tools/converter/guarconv.py esm info "Data Files/Morrowind.esm"
    python tools/converter/guarconv.py plugins merge --profile my-mods
    python tools/converter/guarconv.py data which "textures\\tx_rock_01.dds"
    python tools/converter/guarconv.py mesh check
    python tools/converter/guarconv.py mesh convert --out converted/data "o\\contain_barrel_01.nif"
"""

from __future__ import annotations

import argparse
import concurrent.futures
import difflib
import functools
import io
import itertools
import math
import multiprocessing
import os
import re
import struct
import sys
import time
from collections import defaultdict
from pathlib import Path, PureWindowsPath

sys.path.insert(0, str(Path(__file__).resolve().parent))

import actors  # noqa: E402
import actorstats  # noqa: E402
import alphareport  # noqa: E402
import anim  # noqa: E402
import animset  # noqa: E402
import attach  # noqa: E402
import budget  # noqa: E402
import canvas  # noqa: E402
import cells  # noqa: E402
import dialogue  # noqa: E402
import drivesetup  # noqa: E402
import farparts  # noqa: E402
import farrefs  # noqa: E402
import font  # noqa: E402
import gamesettings  # noqa: E402
import ini  # noqa: E402
import items  # noqa: E402
import music  # noqa: E402
import npccheck  # noqa: E402
import npcs  # noqa: E402
import optin  # noqa: E402
import pathgrids  # noqa: E402
import scripts  # noqa: E402
import solids  # noqa: E402
import splash  # noqa: E402
import terrain  # noqa: E402
import uiskin  # noqa: E402
from bsa import BsaArchive, BsaError, normalize_name  # noqa: E402
from collision import (  # noqa: E402
    ACTORS_NAME,
    PLAYER_MODEL,
    actor_box,
    actors_list,
    attach_collision,
    movement_gmsts,
)
from drives import Drive, describe_path, find_drives  # noqa: E402
from esm import (  # noqa: E402
    ContentFile,
    EsmError,
    cell_key,
    iter_records,
    record_key,
    write_content_file,
    write_record,
)
from firstperson import eye_line, first_person_eye  # noqa: E402
from install import InstallError, data_files, find_installs, parse_openmw_cfg  # noqa: E402, F401
from loadorder import LoadOrderError, flatten, merge  # noqa: E402
from mesh import (  # noqa: E402
    MeshError,
    build_model,
    flatten_model,
    gmd_vertices_sent,
    local_transform,
    node_position,
    read_gmd,
    rename_gmd_texture,
    test_blended_cutouts,
    write_gmd,
)
from nif import (  # noqa: E402
    GEOMETRY_DATA_TYPES,
    NifError,
    describe_tree,
    read_nif,
    texture_names,
    triangle_count,
)
from pack import (  # noqa: E402
    INFO_NAME,
    MODELS_NAME,
    PackError,
    PackReader,
    PackWriter,
    normalize,
)
from profiles import (  # noqa: E402
    ProfileError,
    Resolved,
    create_profile,
    find_file,
    load_profile,
    profiles_dir,
    resolve,
    saved_profiles,
)
from render import render  # noqa: E402
from texture import (  # noqa: E402
    CUTOUT_MAX_SOFT,
    TextureError,
    convert,
    decode_gx_level,
    read_dds,
    read_gtx,
    write_gtx,
    write_png,
)
from vfs import Vfs  # noqa: E402


def human_size(n: float) -> str:
    for unit in ("B", "KB", "MB", "GB"):
        if n < 1024 or unit == "GB":
            return f"{n:.1f} {unit}" if unit != "B" else f"{int(n)} B"
        n /= 1024
    return f"{n:.1f} GB"


def cmd_bsa_list(args: argparse.Namespace) -> int:
    archive = BsaArchive(args.archive)
    ext = args.ext.lower() if args.ext else None
    for entry in archive:
        if ext and not entry.name.endswith(ext):
            continue
        print(f"{entry.size:>10}  {entry.name}")
    return 0


def cmd_bsa_stats(args: argparse.Namespace) -> int:
    archive = BsaArchive(args.archive)
    counts: dict[str, int] = defaultdict(int)
    sizes: dict[str, int] = defaultdict(int)
    for entry in archive:
        ext = PureWindowsPath(entry.name).suffix or "(none)"
        counts[ext] += 1
        sizes[ext] += entry.size

    total = sum(sizes.values())
    print(f"{args.archive}: {len(archive)} files, {human_size(total)}")
    for ext in sorted(sizes, key=sizes.get, reverse=True):
        print(f"  {ext:<8} {counts[ext]:>7} files  {human_size(sizes[ext]):>10}")
    return 0


def cmd_bsa_extract(args: argparse.Namespace) -> int:
    archive = BsaArchive(args.archive)
    entry = archive.find(args.name)
    if entry is None:
        print(f"not found: {args.name}", file=sys.stderr)
        return 1
    out = Path(args.output)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(archive.read(entry))
    print(f"wrote {out} ({human_size(entry.size)})")
    return 0


# ---- content files and load order -----------------------------------------


def cmd_esm_info(args: argparse.Namespace) -> int:
    cf = ContentFile.load(args.file)
    h = cf.header
    print(f"{cf.name}: format {h.version:.2f}, {len(cf.records)} records")
    if h.author:
        print(f"  author:      {h.author}")
    if h.description:
        print(f"  description: {h.description.splitlines()[0] if h.description else ''}")
    for master, _size in h.masters:
        print(f"  master:      {master}")
    counts: dict[str, int] = defaultdict(int)
    for rec in cf.records:
        counts[rec.type] += 1
    for rtype in sorted(counts, key=counts.get, reverse=True):
        print(f"  {rtype:<6} {counts[rtype]:>7}")
    return 0


def check_content_file(path: Path) -> list[str]:
    """Checks that the reader understands a content file completely.

    Returns a list of problems (empty when the file is fine): the file must
    read back byte for byte after being parsed and written again, and every
    record must have an ID the load order merge can use.
    """
    raw = path.read_bytes()
    records = list(iter_records(io.BytesIO(raw), path.name))

    rewritten = io.BytesIO()
    for rec in records:
        write_record(rewritten, rec)

    problems = []
    if rewritten.getvalue() != raw:
        problems.append("does not read back byte for byte after parsing")

    no_id: dict[str, int] = defaultdict(int)
    for rec in records[1:]:  # records[0] is the TES3 header
        if rec.type != "DIAL" and record_key(rec) is None:
            no_id[rec.type] += 1
    for rtype, count in sorted(no_id.items()):
        problems.append(f"{count} {rtype} record(s) have no ID the merge can use")
    return problems


def cmd_esm_check(args: argparse.Namespace) -> int:
    failed = 0
    for name in args.files:
        path = Path(name)
        try:
            problems = check_content_file(path)
        except (EsmError, OSError) as e:
            problems = [str(e)]
        if problems:
            failed += 1
            for problem in problems:
                print(f"FAIL {path.name}: {problem}")
        else:
            print(f"ok   {path.name}")
    print(f"{len(args.files) - failed} of {len(args.files)} file(s) ok")
    return 1 if failed else 0


# ---- game data and profiles ------------------------------------------------------


def resolve_game(args: argparse.Namespace) -> Resolved:
    """The files a command reads: the profile (vanilla unless --profile)
    resolved against the Morrowind install (--data, or found)."""
    base, how = data_files(args.data)
    if how != "--data":
        print(f"Morrowind data: {base} (found: {how})", file=sys.stderr)
    return resolve(load_profile(args.profile), base)


def vfs_for(resolved: Resolved) -> Vfs:
    """The game's files as the engine would see them: loose files over archives."""
    vfs = Vfs()
    for archive in resolved.archives:
        vfs.add_archive(archive)
    for folder in resolved.data_dirs:
        vfs.add_dir(folder)
    return vfs


def build_vfs(args: argparse.Namespace) -> Vfs:
    return vfs_for(resolve_game(args))


def confirm_profile(resolved: Resolved, args: argparse.Namespace, asked: bool = False) -> bool:
    """Before writing anything from a non-vanilla profile, show what's in it
    and ask (Content policy rule 5). --yes skips the question, as does a
    yes to the setup program's own (asked: the recommended set)."""
    if resolved.profile.is_vanilla:
        return True
    for line in resolved.summary():
        print(line)
    if args.yes or asked:
        return True
    if not sys.stdin.isatty():
        print("error: not vanilla; add --yes to build with these files", file=sys.stderr)
        return False
    answer = input("Build with these files? [y/N] ").strip().lower()
    return answer in ("y", "yes")


def cmd_plugins_merge(args: argparse.Namespace) -> int:
    resolved = resolve_game(args)
    if args.files:
        # An explicit load order, for testing: each file named on the command line.
        paths = []
        for name in args.files:
            path = Path(name) if Path(name).is_file() else find_file(name, resolved.data_dirs)
            if path is None:
                print(f"error: can't find {name}", file=sys.stderr)
                return 1
            paths.append(path)
    else:
        paths = resolved.content
        if args.out and not confirm_profile(resolved, args):
            return 1
    files = [ContentFile.load(path) for path in paths]

    world = merge(files, allow_missing_masters=args.allow_missing_masters)

    print(f"Load order ({len(files)} files):")
    for i, (cf, st) in enumerate(zip(world.files, world.stats)):
        refs = f"refs +{st.refs_added} ~{st.refs_changed} -{st.refs_deleted}"
        infos = f"responses +{st.infos_added} ~{st.infos_changed} -{st.infos_deleted}"
        print(
            f"  [{i:>2}] {cf.name:<32} records +{st.added} ~{st.overridden} -{st.deleted}; "
            f"{refs}; {infos}" + (f"; skipped {st.skipped}" if st.skipped else "")
        )

    counts = world.type_counts()
    print("Merged world:")
    for rtype in sorted(counts, key=counts.get, reverse=True):
        print(f"  {rtype:<6} {counts[rtype]:>7}")
    refs = sum(len(c.refs) for c in world.cells.values())
    print(f"  references: {refs} ({world.moved_ref_count()} moved)")

    conflicts = world.conflicts()
    if conflicts and args.conflicts > 0:
        shown = min(len(conflicts), args.conflicts)
        print(f"Records changed by more than one file ({len(conflicts)}; showing {shown}):")
        for key, sources in conflicts[: args.conflicts]:
            chain = " -> ".join(world.files[i].name for i in sources)
            print(f"  {' '.join(str(k) for k in key)}: {chain}")

    for w in world.warnings[:50]:
        print(f"warning: {w}", file=sys.stderr)
    if len(world.warnings) > 50:
        print(f"warning: ...and {len(world.warnings) - 50} more", file=sys.stderr)

    if args.out:
        header, records = flatten(world)
        write_content_file(args.out, header, records)
        print(f"wrote {args.out} ({len(records)} records)")
    return 0


def cmd_data_which(args: argparse.Namespace) -> int:
    vfs = build_vfs(args)
    status = 0
    for name in args.names:
        src = vfs.find(name)
        if src is None:
            print(f"{name}: not found")
            status = 1
        else:
            print(f"{name}: {src.kind} {src.path}")
    return status


def _model_key(path: str) -> str:
    """A model path as records name it, comparable: x\\a.nif."""
    return normalize_name(path).lstrip("\\").removeprefix("meshes\\")


def _cell_label(cell) -> tuple[str, str]:
    """A cell's name for people, and the OpenMW console command to go there."""
    key = cell_key(cell.header)
    name = cell.header.string("NAME") or ""
    if key is not None and key[1] == "int":
        return f"{name} (interior)", f'coc "{name}"'
    x, y = (key[2], key[3]) if key is not None else (0, 0)
    region = cell.header.string("RGNN") or ""
    label = f"{name or region or 'wilderness'} (exterior {x}, {y})"
    return label, f"coe {x} {y}"


def cmd_data_uses(args: argparse.Namespace) -> int:
    """Where a model is used: the objects that use it, and the cells that
    place those objects, so it can be found in the game."""
    resolved = resolve_game(args)
    world = merge([ContentFile.load(p) for p in resolved.content])
    target = _model_key(args.model)
    ids = {}
    used_models: set[str] = set()
    for key, (rec, _source) in world.records.items():
        # Objects are keyed (type, id); others, like LAND (type, x, y), have no model.
        if len(key) != 2 or not isinstance(key[1], str):
            continue
        model = rec.string("MODL")
        if not model:
            continue
        used_models.add(_model_key(model))
        if _model_key(model) == target:
            ids[key[1]] = key[0]
    if not ids:
        print(f"no object uses {args.model}: the game has it but never places it")
        close = difflib.get_close_matches(target, sorted(used_models), n=8, cutoff=0.6)
        if close:
            print("models with similar names that objects do use: " + ", ".join(close))
        return 1
    print(f"{args.model} is used by: " + ", ".join(f"{t} {i}" for i, t in sorted(ids.items())))

    places = []
    for cell in world.cells.values():
        count = 0
        for ref in cell.refs.values():
            name = next((s.zstring() for s in ref.subrecords if s.tag == "NAME"), "")
            if name.lower() in ids:
                count += 1
        if count:
            places.append((count, *_cell_label(cell)))
    if not places:
        print("It isn't placed in any cell (it may be used by scripts or leveled lists).")
        return 0
    total = sum(p[0] for p in places)
    print(f"Placed {total} times in {len(places)} cells (OpenMW console command to go there):")
    for count, label, command in sorted(places, key=lambda p: (-p[0], p[1]))[: args.limit]:
        print(f"  {count:>3}  {label:<48} {command}")
    if len(places) > args.limit:
        print(f"  ...and {len(places) - args.limit} more cells")
    return 0


def cmd_scripts_check(args: argparse.Namespace) -> int:
    """Compiles every script in the load order with OpenMW's compiler, as
    OpenMW does when it first runs each one, and reports what fails."""
    scriptc = scripts.find_scriptc()
    if scriptc is None:
        print(
            "error: no scriptc, the script compiler: build it with `make scriptc` "
            "(it needs a C++ compiler)",
            file=sys.stderr,
        )
        return 1
    resolved = resolve_game(args)
    world = merge([ContentFile.load(p) for p in resolved.content])
    start = time.time()
    compiled: dict[str, bytes] = {}
    try:
        results, other = scripts.compile_all(world, scriptc, args.script, compiled)
        table = scripts.functions(scriptc)
    except (RuntimeError, OSError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    failed = [r for r in results if not r.ok]
    warned = [r for r in results if r.ok and r.warnings]
    for r in failed + (warned if args.warnings or args.script else []):
        for line in r.messages:
            print(f"  {line}")
        print(f"{'FAILED' if not r.ok else 'warned'} {r.name}")
    for line in other:
        print(line)
    if args.script:
        for r in results:
            if r.ok:
                s, l_, f = r.locals
                print(
                    f"ok {r.name}: {r.instructions} instructions; locals: {s} short, {l_} long, "
                    f"{f} float"
                )
    instructions = sum(r.instructions for r in results)
    plural = "" if len(results) == 1 else "s"
    print(
        f"{len(results)} script{plural}: {len(results) - len(failed)} compiled "
        f"({instructions} instructions, {instructions * 4 // 1024} KB), {len(failed)} failed, "
        f"{len(warned)} with warnings{'' if args.warnings else ' (--warnings lists them)'}; "
        f"{time.time() - start:.1f} s"
    )
    report_functions(compiled, table, args.functions)
    return 1 if failed else 0


def report_functions(compiled: dict[str, bytes], table: list, list_all: bool) -> None:
    """Which game functions the scripts call that Guar doesn't have yet,
    the most called first."""
    have = scripts.guar_functions(table)
    if have is None:
        return  # no engine source beside the converter (a bundled setup program)
    c = scripts.coverage(compiled, table, have)
    print(
        f"game functions: the scripts call {c['used']}; Guar has {c['have']} of them; "
        f"{c['complete']} of {c['scripts']} compiled scripts call only those"
    )
    if not c["missing"]:
        return
    shown = c["missing"] if list_all else c["missing"][:20]
    print(
        "not in Guar yet, by how many scripts call them"
        + ("" if list_all or len(shown) == len(c["missing"]) else " (--functions lists them all)")
        + ":"
    )
    for name, count in shown:
        print(f"  {name:<24} {count}")


def cmd_data_start(args: argparse.Namespace) -> int:
    """Where an interior starts (a new game, coc, the Wii's cell page), as
    OpenMW finds it, and every door leading in and out, to see why."""
    resolved = resolve_game(args)
    world = merge([ContentFile.load(p) for p in resolved.content])
    wanted = args.cell.lower()
    names = [c.header.string("NAME") or "" for k, c in world.cells.items() if k[1] == "int"]
    match = [n for n in names if n.lower() == wanted] or [n for n in names if wanted in n.lower()]
    if not match:
        print(f"no interior named like {args.cell!r}")
        return 1
    name = sorted(match, key=len)[0]
    kinds = cells.object_kinds(world)
    found = cells.interior_position(world, name, kinds)
    if found is None:
        print(f"{name}: no door leads in and it has no statics: OpenMW starts at 0 0 0")
    else:
        pos, yaw, how = found
        print(f"{name}: starts at {pos[0]:.0f} {pos[1]:.0f} {pos[2]:.0f}, facing {yaw:.2f}: {how}")
    want = ("CELL", "int", name.lower())

    def door_rows(cell):
        for ref in cell.refs.values():
            if any(s.tag == "DELE" for s in ref.subrecords):
                continue
            obj = next((s.zstring() for s in ref.subrecords if s.tag == "NAME"), "")
            if kinds.get(obj.lower()) != "DOOR":
                continue
            dest = cells._door_destination(ref)
            if dest is not None:
                yield obj, dest

    print("its doors that lead somewhere:")
    for obj, (key, pos, _yaw) in door_rows(world.cells[want]):
        where = key[2] if key[1] == "int" else f"exterior {key[2]},{key[3]}"
        print(f"  {obj} -> {where} at {pos[0]:.0f} {pos[1]:.0f} {pos[2]:.0f}")
    print("doors into it:")
    for cell in world.cells.values():
        for obj, (key, pos, _yaw) in door_rows(cell):
            if key == want:
                label, _command = _cell_label(cell)
                hidden = (
                    " (a hidden marker: not used)" if obj.lower() in cells.HIDDEN_MARKERS else ""
                )
                print(f"  {obj} in {label} -> {pos[0]:.0f} {pos[1]:.0f} {pos[2]:.0f}{hidden}")
    return 0


def cmd_ini_show(args: argparse.Namespace) -> int:
    """The Morrowind.ini values a build will use, as OpenMW imports them."""
    base, how = data_files(args.data)
    values, path, from_ini = ini.load(base)
    if path is None:
        print(f"no Morrowind.ini next to {base}: using OpenMW's defaults only")
    else:
        print(f"{path}: {from_ini} values, plus OpenMW's defaults for the rest")
    kinds = {int: 0, float: 0, str: 0}
    for value in values.values():
        kinds[type(value)] += 1
    print(
        f"{len(values)} values: {kinds[int]} whole numbers, {kinds[float]} decimals, "
        f"{kinds[str]} text"
    )
    shown = [k for k in sorted(values) if not args.match or args.match.lower() in k.lower()]
    for key in shown if (args.all or args.match) else shown[:12]:
        print(f"  {key} = {values[key]}")
    if not (args.all or args.match) and len(shown) > 12:
        print(f"  ...and {len(shown) - 12} more (--all, or a part of a name like Weather_Clear)")
    return 0


def cmd_data_find(args: argparse.Namespace) -> int:
    found = find_installs()
    if not found:
        print("Morrowind not found. Give its Data Files folder with --data.")
        return 1
    for i, (how, folder) in enumerate(found):
        print(f"{'*' if i == 0 else ' '} {folder}  ({how})")
    if len(found) > 1:
        print("* is used unless you give --data")
    return 0


def cmd_profile_list(args: argparse.Namespace) -> int:
    print("vanilla  (built in: official content only)")
    for name in saved_profiles():
        print(name)
    print(f"saved profiles are in {profiles_dir()}")
    return 0


def cmd_profile_show(args: argparse.Namespace) -> int:
    args.profile = args.name
    resolved = resolve_game(args)
    for line in resolved.summary():
        print(line)
    print(f"Data Files: {resolved.base}")
    print("Load order:")
    for i, path in enumerate(resolved.content):
        print(f"  [{i:>2}] {path.name}  ({path.parent})")
    print("Archives:")
    for path in resolved.archives:
        print(f"       {path.name}  ({path.parent})")
    if len(resolved.data_dirs) > 1:
        print("Loose files (later folders win):")
        for folder in resolved.data_dirs:
            print(f"       {folder}")
    return 0


def cmd_profile_new(args: argparse.Namespace) -> int:
    path = create_profile(args.name)
    print(f"wrote {path}")
    print("Edit it to add files, then use it with --profile " + args.name)
    return 0


# ---- textures ------------------------------------------------------------------


def read_game_file(
    name: str, args: argparse.Namespace, folder: str = "textures"
) -> tuple[str, bytes]:
    """Reads a file from disk, or else from the game data (loose files and
    BSAs), also trying it inside folder. Returns (display name, bytes)."""
    path = Path(name)
    if path.is_file():
        return path.name, path.read_bytes()
    vfs = build_vfs(args)
    for candidate in (name, folder + "\\" + name):
        if candidate in vfs:
            return candidate, vfs.read(candidate)
    raise OSError(f"{name}: not found in the game data")


def cmd_texture_convert(args: argparse.Namespace) -> int:
    name, data = read_game_file(args.input, args)
    image = read_dds(data, name)
    tex, warnings = convert(image, max_size=args.max_size)
    out = Path(args.output)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(write_gtx(tex))
    print(
        f"{name}: {image.format} {image.width}x{image.height} ({len(image.levels)} levels) -> "
        f"{tex.format_name} {tex.width}x{tex.height} ({tex.levels} levels), "
        f"{human_size(len(tex.data))}{', alpha' if tex.has_alpha else ''}"
    )
    for w in warnings:
        print(f"  note: {w}")
    print(f"wrote {out}")
    return 0


# Each worker process builds its own view of the game data once.
_worker_vfs: Vfs | None = None


def _worker_init(resolved: Resolved) -> None:
    global _worker_vfs
    _worker_vfs = vfs_for(resolved)


def _texture_worker(job: tuple[str, int]) -> dict:
    """Converts one texture in memory and reports what happened."""
    name, max_size = job
    assert _worker_vfs is not None
    data = _worker_vfs.read(name)
    try:
        image = read_dds(data, name)
        tex, warnings = convert(image, max_size=max_size)
    except TextureError as e:
        return {"name": name, "error": str(e), "in_bytes": len(data)}
    return {
        "name": name,
        "in_format": image.format,
        "out_format": tex.format_name + _alpha_label(tex),
        "soft_alpha": tex.soft_alpha,
        "in_bytes": len(data),
        "out_bytes": len(tex.data),
        "warnings": warnings,
    }


def _alpha_label(tex) -> str:
    if not tex.has_alpha:
        return ""
    return " (cut-out)" if tex.format_name == "CMPR" else " (alpha)"


# Buckets for how much of a texture is partly transparent (texture check).
SOFT_ALPHA_BUCKETS = [0.01, 0.05, 0.10, 0.25, 0.50, 1.0]


def _texture_note_kind(warning: str) -> str:
    """Groups convert()'s warnings into a few kinds for the summary."""
    if warning.startswith("reduced"):
        return "reduced to the size cap"
    if "power of two" in warning:
        return "not a power of two"
    if "no smaller mipmaps" in warning:
        return "over the size cap with no smaller mipmaps"
    return warning


def cmd_texture_check(args: argparse.Namespace) -> int:
    """Converts every texture in the game data in memory and reports totals,
    so the converter is tested against real files without writing anything."""
    resolved = resolve_game(args)
    vfs = vfs_for(resolved)
    names = [n for n in vfs.names() if n.endswith(".dds")]
    other = [n for n in vfs.names() if n.startswith("textures\\") and not n.endswith(".dds")]
    if not names:
        print("error: no .dds files found (check --data)", file=sys.stderr)
        return 1

    start = time.time()
    results = []
    jobs = [(name, args.max_size) for name in names]
    with concurrent.futures.ProcessPoolExecutor(
        initializer=_worker_init, initargs=(resolved,)
    ) as pool:
        for i, result in enumerate(pool.map(_texture_worker, jobs, chunksize=16), 1):
            results.append(result)
            if i % 500 == 0 or i == len(jobs):
                print(f"  {i}/{len(jobs)} textures...", file=sys.stderr)

    failed = [r for r in results if "error" in r]
    ok = [r for r in results if "error" not in r]
    kinds: dict[str, int] = defaultdict(int)
    for r in ok:
        kinds[f"{r['in_format']} -> {r['out_format']}"] += 1
    notes: dict[str, list[str]] = defaultdict(list)
    for r in ok:
        for warning in r["warnings"]:
            notes[_texture_note_kind(warning)].append(r["name"])

    elapsed = time.time() - start
    print(f"{len(results)} textures in {elapsed:.0f} s: {len(ok)} converted, {len(failed)} failed")
    for kind, count in sorted(kinds.items(), key=lambda kv: -kv[1]):
        print(f"  {kind:<28} {count:>6}")
    soft = [r["soft_alpha"] for r in ok if r["soft_alpha"] > 0.0]
    if soft:
        print(
            f"  partly transparent texels, share per texture (cut-out limit {CUTOUT_MAX_SOFT:.0%}):"
        )
        low = 0.0
        for high in SOFT_ALPHA_BUCKETS:
            count = sum(1 for f in soft if low < f <= high)
            print(f"    {low * 100:>3.0f}% - {high * 100:>3.0f}%  {count:>6} textures")
            low = high
    total_in = sum(r["in_bytes"] for r in ok)
    total_out = sum(r["out_bytes"] for r in ok)
    print(f"  size: {human_size(total_in)} as DDS -> {human_size(total_out)} for the Wii")
    for kind, files in sorted(notes.items()):
        print(f"  note: {len(files)} {kind}, e.g. {files[0]}")
    if other:
        print(f"  note: {len(other)} non-DDS textures not handled yet, e.g. {other[0]}")
    for r in failed[:20]:
        print(f"FAIL {r['error']}")
    if len(failed) > 20:
        print(f"FAIL ...and {len(failed) - 20} more")
    return 1 if failed else 0


def cmd_texture_info(args: argparse.Namespace) -> int:
    tex = read_gtx(Path(args.file).read_bytes(), args.file)
    print(
        f"{args.file}: {tex.format_name} {tex.width}x{tex.height}, {tex.levels} levels, "
        f"{human_size(len(tex.data))}{', alpha' if tex.has_alpha else ''}"
    )
    return 0


def cmd_texture_preview(args: argparse.Namespace) -> int:
    tex = read_gtx(Path(args.input).read_bytes(), args.input)
    if not 0 <= args.level < tex.levels:
        print(f"error: {args.input} has levels 0 to {tex.levels - 1}", file=sys.stderr)
        return 1
    width, height, rgba = decode_gx_level(tex, args.level)
    Path(args.output).write_bytes(write_png(width, height, rgba))
    print(f"wrote {args.output} ({width}x{height}, as the Wii will show it)")
    return 0


# ---- meshes --------------------------------------------------------------------


def _mesh_worker(name: str) -> dict:
    """Reads one model in memory and reports what's in it."""
    assert _worker_vfs is not None
    data = _worker_vfs.read(name)
    try:
        nif = read_nif(data)
    except NifError as e:
        return {"name": name, "error": str(e)}
    types: dict[str, int] = defaultdict(int)
    shapes = vertices = triangles = skinned = 0
    largest = (0, 0)
    for rec in nif.records:
        types[rec.type] += 1
        if rec.type in ("NiTriShape", "NiTriStrips"):
            shapes += 1
            skinned += rec.skin >= 0
            geom = nif.get(rec.data)
            if geom is not None and geom.type in GEOMETRY_DATA_TYPES:
                counts = (geom.num_vertices, triangle_count(geom))
                vertices += counts[0]
                triangles += counts[1]
                largest = max(largest, counts)
    result = {
        "name": name,
        "bytes": len(data),
        "types": dict(types),
        "shapes": shapes,
        "vertices": vertices,
        "triangles": triangles,
        "skinned": skinned,
        "largest": largest,
        "textures": texture_names(nif),
    }
    if name.endswith(".nif"):
        result.update(_convert_in_memory(nif))
    return result


def _convert_in_memory(nif) -> dict:
    """Converts a model without writing it, for mesh check."""
    try:
        flat = flatten_model(nif)
        out = {"skipped": flat.skipped, "notes": sorted(set(flat.notes))}
        if not flat.shapes:
            out["convert"] = "nothing to draw"
            return out
        model = build_model(flat)
        out["notes"] = sorted(set(flat.notes))  # and what building it repaired
    except MeshError as e:
        return {"convert": f"error: {e}"}
    gmd = write_gmd(model)
    out.update(
        convert="ok",
        gmd_bytes=len(gmd),
        vertices_sent=gmd_vertices_sent(gmd),
        batches=len(model.batches),
        positions=len(model.positions),
        out_triangles=model.triangle_count,
    )
    return out


def _error_kind(message: str) -> str:
    """Groups errors that differ only in numbers (offsets, indices)."""
    return re.sub(r"\d+", "N", message)


def _find_directory(path: str, directory: str) -> int | None:
    """Where a whole path component named directory starts, if one does
    (and isn't the last component)."""
    pos = 0
    while (pos := path.find(directory + "\\", pos)) != -1:
        if pos == 0 or path[pos - 1] == "\\":
            return pos
        pos += len(directory)
    return None


def texture_candidates(name: str) -> list[str]:
    """Where the game looks for a texture a model names, in order, following
    OpenMW's correctTexturePath (components/misc/resourcehelpers.cpp):

    1. Anything before a "textures" (or "bookart") folder in the name is
       dropped; a name without one goes in textures.
    2. The .dds version first (Bethesda converted the textures to DDS but
       kept the .tga and .bmp names in models), then the name as written.
    3. The same two, directly in textures, without subfolders."""
    path = name.replace("/", "\\").lower().lstrip("\\")
    for top in ("textures", "bookart"):
        pos = _find_directory(path, top)
        if pos is not None:
            path = path[pos:]
            break
    else:
        path = "textures\\" + path
    stem, dot, ext = path.rpartition(".")
    named = [stem + ".dds", path] if dot and "\\" not in ext and ext != "dds" else [path]
    flat = ["textures\\" + p.rsplit("\\", 1)[-1] for p in named]
    return list(dict.fromkeys(named + flat))


def cmd_mesh_check(args: argparse.Namespace) -> int:
    """Reads every model and animation in the game data in memory and reports
    totals, so the NIF reader is tested against real files."""
    resolved = resolve_game(args)
    vfs = vfs_for(resolved)
    names = [n for n in vfs.names() if n.endswith((".nif", ".kf"))]
    if not names:
        print("error: no .nif or .kf files found (check --data)", file=sys.stderr)
        return 1

    start = time.time()
    results = []
    with concurrent.futures.ProcessPoolExecutor(
        initializer=_worker_init, initargs=(resolved,)
    ) as pool:
        for i, result in enumerate(pool.map(_mesh_worker, names, chunksize=16), 1):
            results.append(result)
            if i % 500 == 0 or i == len(names):
                print(f"  {i}/{len(names)} files...", file=sys.stderr)

    failed = [r for r in results if "error" in r]
    ok = [r for r in results if "error" not in r]
    elapsed = time.time() - start
    print(f"{len(results)} files in {elapsed:.0f} s: {len(ok)} read, {len(failed)} failed")

    shapes = sum(r["shapes"] for r in ok)
    print(
        f"  {shapes} shapes: {sum(r['vertices'] for r in ok)} vertices, "
        f"{sum(r['triangles'] for r in ok)} triangles"
    )
    if ok:
        big = max(ok, key=lambda r: r["largest"])
        print(
            f"  largest shape: {big['largest'][0]} vertices, {big['largest'][1]} triangles "
            f"({big['name']})"
        )
        sizes = sorted(r["largest"][0] for r in ok if r["shapes"])
        if sizes:
            print(
                f"  largest shape per model, median: {sizes[len(sizes) // 2]} vertices; "
                f"over 1000 vertices: {sum(1 for v in sizes if v > 1000)} models"
            )
    skinned = [r for r in ok if r["skinned"]]
    print(f"  skinned shapes: {sum(r['skinned'] for r in ok)} in {len(skinned)} files")

    named: dict[str, str] = {}
    for r in ok:
        for tex in r["textures"]:
            named.setdefault(tex.lower(), r["name"])
    missing = [
        (tex, model)
        for tex, model in sorted(named.items())
        if not any(c in vfs for c in texture_candidates(tex))
    ]
    print(f"  textures named: {len(named)} different, {len(missing)} not found")
    for tex, model in missing[:10]:
        print(f"    not found: {tex} (in {model})")
    if len(missing) > 10:
        print(f"    ...and {len(missing) - 10} more")

    _report_conversion([r for r in ok if "convert" in r])

    files_using: dict[str, int] = defaultdict(int)
    total: dict[str, int] = defaultdict(int)
    for r in ok:
        for t, n in r["types"].items():
            files_using[t] += 1
            total[t] += n
    print("  record types (files, records):")
    for t in sorted(total, key=lambda t: -files_using[t]):
        print(f"    {t:<28} {files_using[t]:>6} {total[t]:>8}")

    groups: dict[str, list[dict]] = defaultdict(list)
    for r in failed:
        groups[_error_kind(r["error"])].append(r)
    for kind, rs in sorted(groups.items(), key=lambda kv: -len(kv[1])):
        print(f"FAIL {len(rs)} files: {kind}")
        print(f"     e.g. {rs[0]['name']}: {rs[0]['error']}")
    return 1 if failed else 0


def cmd_mesh_info(args: argparse.Namespace) -> int:
    name, data = read_game_file(args.input, args, folder="meshes")
    nif = read_nif(data, name)
    print(f"{name}: {len(nif.records)} records, {len(nif.roots)} root{'s' * (len(nif.roots) != 1)}")
    for line in describe_tree(nif):
        print("  " + line)
    counts: dict[str, int] = defaultdict(int)
    for rec in nif.records:
        counts[rec.type] += 1
    print("records: " + ", ".join(f"{t} {n}" for t, n in sorted(counts.items())))
    textures = texture_names(nif)
    if textures:
        print("textures: " + ", ".join(dict.fromkeys(textures)))
    flat = flatten_model(nif)
    if flat.shapes:
        print("as converted, per shape:")
        for inst in flat.shapes:
            for line in _describe_converted_shape(inst):
                print("  " + line)
    for reason, n in sorted(flat.skipped.items()):
        print(f"left out: {n} {reason} shapes")
    return 0


VERTEX_COLOR_MODES = {0: "not used", 1: "used as emissive", 2: "used as ambient and diffuse"}
BLEND_FACTORS = [
    "ONE", "ZERO", "SRC_COLOR", "INV_SRC_COLOR", "DST_COLOR", "INV_DST_COLOR",
    "SRC_ALPHA", "INV_SRC_ALPHA", "DST_ALPHA", "INV_DST_ALPHA", "SRC_ALPHA_SATURATE",
]  # fmt: skip
TEST_FUNCTIONS = ["ALWAYS", "LESS", "EQUAL", "LEQUAL", "GREATER", "NOTEQUAL", "GEQUAL", "NEVER"]


def _ranges(values, size: int, names: str) -> str:
    """Per-channel min-max of a flat array, like 'R 0.10-1.00 G ...'."""
    parts = []
    for k, label in enumerate(names):
        channel = values[k::size]
        parts.append(f"{label} {min(channel):.2f}-{max(channel):.2f}")
    return " ".join(parts)


def _describe_converted_shape(inst) -> list[str]:
    """What the converter made of one shape: material, colors, alpha."""
    m, data, shape = inst.material, inst.data, inst.shape
    tex = f"{m.texture} (wrap {m.clamp})" if m.texture else "none"
    lines = [f"{shape.name or shape.type}: {len(inst.triangles)} triangles, texture {tex}"]
    if data.colors:
        lines.append(
            f"    vertex colors {VERTEX_COLOR_MODES[m.vertex_colors]}: "
            + _ranges(data.colors, 4, "RGBA")
        )
    if m.alpha_flags:
        f = m.alpha_flags
        desc = []
        if f & 1:
            desc.append(f"blend {BLEND_FACTORS[(f >> 1) & 15]}/{BLEND_FACTORS[(f >> 5) & 15]}")
        if f & 0x200:
            desc.append(f"test {TEST_FUNCTIONS[(f >> 10) & 7]} {m.alpha_threshold}")
        lines.append(f"    alpha flags {f:#06x}: {', '.join(desc) or 'off'}")
    lines.append(
        "    material: diffuse {:.2f} {:.2f} {:.2f} alpha {:.2f}, ambient {:.2f} {:.2f} {:.2f}, "
        "emissive {:.2f} {:.2f} {:.2f}".format(*m.diffuse, *m.ambient, *m.emissive)
    )
    if data.uv_sets and m.texture:
        lines.append("    texture coordinates: " + _ranges(data.uv_sets[0], 2, "UV"))
    flags = [
        name
        for bit, name in ((1, "two-sided"), (2, "no depth test"), (4, "no depth write"))
        if m.render_flags & bit
    ]
    if flags:
        lines.append("    " + ", ".join(flags))
    return lines


def _report_conversion(results: list[dict]) -> None:
    """The conversion half of mesh check: what became .gmd data and what
    was left out."""
    converted = [r for r in results if r["convert"] == "ok"]
    empty = [r for r in results if r["convert"] == "nothing to draw"]
    errors = [r for r in results if r["convert"].startswith("error")]
    print(
        f"  converted to .gmd: {len(converted)} models, {len(empty)} with nothing to draw "
        f"yet, {len(errors)} errors"
    )
    if converted:
        nif_bytes = sum(r["bytes"] for r in converted)
        gmd_bytes = sum(r["gmd_bytes"] for r in converted)
        triangles = sum(r["out_triangles"] for r in converted)
        sent = sum(r["vertices_sent"] for r in converted)
        print(
            f"    size: {human_size(nif_bytes)} as NIF -> {human_size(gmd_bytes)} as .gmd; "
            f"{sum(r['batches'] for r in converted)} batches, {triangles} triangles"
        )
        print(
            f"    vertices sent to the GPU: {sent}, {sent / max(triangles, 1):.2f} per triangle "
            "(3.00 without strips)"
        )
        big = max(converted, key=lambda r: r["positions"])
        print(f"    most positions in one model: {big['positions']} ({big['name']})")
        biggest = max(converted, key=lambda r: r["gmd_bytes"])
        print(f"    largest .gmd: {human_size(biggest['gmd_bytes'])} ({biggest['name']})")
    skipped: dict[str, list[str]] = defaultdict(list)
    for r in results:
        for reason, n in r.get("skipped", {}).items():
            skipped[reason].extend([r["name"]] * n)
    for reason, names in sorted(skipped.items(), key=lambda kv: -len(kv[1])):
        print(f"    left out: {len(names)} {reason} shapes, e.g. {names[0]}")
    notes: dict[str, list[str]] = defaultdict(list)
    for r in results:
        for note in r.get("notes", ()):
            notes[note].append(r["name"])
    for note, names in sorted(notes.items()):
        print(f"    note: {len(names)} models with {note}, e.g. {names[0]}")
    groups: dict[str, list[dict]] = defaultdict(list)
    for r in errors:
        groups[_error_kind(r["convert"])].append(r)
    for kind, rs in sorted(groups.items(), key=lambda kv: -len(kv[1])):
        print(f"FAIL {len(rs)} models: {kind}")
        print(f"     e.g. {rs[0]['name']}: {rs[0]['convert']}")


def find_texture(name: str, vfs: Vfs) -> str | None:
    """The game data path of a texture a model names, or None if missing."""
    for candidate in texture_candidates(name):
        if candidate in vfs:
            return candidate
    return None


def gtx_path(game_path: str) -> str:
    """Where a converted texture goes, relative to the output folder:
    textures\\tx_a.dds -> textures/tx_a.gtx."""
    stem = game_path.rsplit(".", 1)[0] if "." in game_path else game_path
    return stem.replace("\\", "/") + ".gtx"


def _output_texture_path(
    texture: str, vfs: Vfs, missing: list[str], sources: dict[str, str]
) -> str:
    """Where a model's texture goes in the output. Notes the game file it
    comes from in sources, or the texture in missing."""
    found = find_texture(texture, vfs)
    if found is None:
        missing.append(texture)
        return gtx_path(texture_candidates(texture)[0])
    sources[gtx_path(found)] = found
    return gtx_path(found)


def model_game_path(name: str, vfs: Vfs) -> str:
    for candidate in (name, "meshes\\" + name):
        if candidate in vfs:
            return normalize_name(candidate)
    # Suggest models with similar names, as they'd be typed (without meshes\\).
    key = normalize_name(name).removeprefix("meshes\\")
    models = [
        n[len("meshes\\") :] for n in vfs.names() if n.startswith("meshes\\") and n.endswith(".nif")
    ]
    close = difflib.get_close_matches(key, models, n=5, cutoff=0.6)
    hint = f"; similar: {', '.join(close)}" if close else ""
    raise OSError(f"{name}: not found in the game data{hint}")


def cmd_mesh_convert(args: argparse.Namespace) -> int:
    """Converts models and the textures they use into a folder laid out
    like the Wii's data folder, and lists the models in models.txt."""
    resolved = resolve_game(args)
    if not confirm_profile(resolved, args):
        return 1
    vfs = vfs_for(resolved)
    out_dir = Path(args.out)
    done_textures: set[str] = set()
    texture_sources: dict[str, str] = {}  # output .gtx path -> the game file it comes from
    cutout_textures: set[str] = set()  # those that became 1-bit cut-outs
    converted: list[str] = []
    status = 0
    for name in args.models:
        missing: list[str] = []
        try:
            game_path = model_game_path(name, vfs)
            nif = read_nif(vfs.read(game_path), game_path)
            flat = flatten_model(nif)
            model = build_model(
                flat,
                functools.partial(
                    _output_texture_path, vfs=vfs, missing=missing, sources=texture_sources
                ),
            )
            collision = attach_collision(model, nif)
        except (OSError, NifError, MeshError) as e:
            # Keep going, so one wrong name doesn't lose the others.
            print(f"error: {name}: {e}" if name not in str(e) else f"error: {e}")
            status = 1
            continue
        rel = gtx_path(game_path)[: -len(".gtx")] + ".gmd"
        target = out_dir / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        gmd = write_gmd(model)
        print(
            f"{game_path}: {len(model.batches)} batches, {model.triangle_count} triangles, "
            f"{len(model.positions)} positions, {gmd_vertices_sent(gmd)} vertices sent "
            f"-> {rel} ({human_size(len(gmd))})"
        )
        for reason, n in sorted(flat.skipped.items()):
            print(f"  left out: {n} {reason} shapes")
        if collision["none"]:
            print(f"  collision: none ({collision['none']})")
        else:
            print(
                f"  collision: {collision['triangles']} triangles "
                f"({human_size(collision['bytes'])})"
            )
        for note in sorted(set(flat.notes)):
            print(f"  note: {note}")
        for texture in missing:
            print(f"  texture not found: {texture}")
            status = 1

        for texture in model.textures:
            if texture in done_textures:
                continue
            done_textures.add(texture)
            source = texture_sources.get(texture)
            if source is None:
                continue  # missing, reported above
            if not source.endswith(".dds"):
                print(f"  {texture}: not converted, only DDS textures convert so far ({source})")
                status = 1
                continue
            image = read_dds(vfs.read(source), source)
            tex, _warnings = convert(image, max_size=args.max_size)
            tex_target = out_dir / texture
            tex_target.parent.mkdir(parents=True, exist_ok=True)
            tex_target.write_bytes(write_gtx(tex))
            if _is_cutout(tex):
                cutout_textures.add(texture)
            print(f"  {texture}: {tex.format_name} {tex.width}x{tex.height}")

        gmd, _changed = test_blended_cutouts(gmd, lambda t: t in cutout_textures)
        target.write_bytes(gmd)
        converted.append(rel)

    listing = out_dir / "models.txt"
    known = [line.strip() for line in listing.read_text().splitlines()] if listing.is_file() else []
    known = [line for line in known if line]
    for rel in converted:
        if rel not in known:
            known.append(rel)
    listing.write_text("".join(line + "\n" for line in known))
    print(f"wrote {len(converted)} models to {out_dir} ({len(known)} in models.txt)")
    return status


def _data_root(gmd: Path) -> Path:
    """The output folder a .gmd file was written to (the parent of meshes/)."""
    for parent in gmd.resolve().parents:
        if parent.name.lower() == "meshes":
            return parent.parent
    return gmd.resolve().parent


def cmd_mesh_preview(args: argparse.Namespace) -> int:
    path = Path(args.input)
    model = read_gmd(path.read_bytes(), args.input)
    root = Path(args.root) if args.root else _data_root(path)

    def load_texture(name: str):
        tex_file = root / name
        if not tex_file.is_file():
            print(f"  texture not found: {tex_file}")
            return None
        return decode_gx_level(read_gtx(tex_file.read_bytes(), name), 0)

    width, height = args.width, args.height
    rgba = render(model, width, height, load_texture)
    Path(args.output).write_bytes(write_png(width, height, rgba))
    print(f"wrote {args.output} ({width}x{height}, {model.triangle_count} triangles)")
    return 0


# ---- pack ------------------------------------------------------------------------


# A worker's animation sets, built once for the models that use each.
_worker_sets: dict[tuple, animset.AnimSet | None] = {}


def _animation_set(skeleton: str, sources) -> animset.AnimSet | None:
    """The set for a skeleton (or a creature's model) and its .kf files,
    with where its bones go, for the models' bounds."""
    assert _worker_vfs is not None
    key = (skeleton, tuple(sources))
    if key not in _worker_sets:
        nif = read_nif(_worker_vfs.read(skeleton), skeleton)
        kfs = [anim.read_kf(read_nif(_worker_vfs.read(k), k)) for k in sources]
        found = animset.build(nif, [kf for kf in kfs if kf is not None]) if kfs else None
        if found is not None:
            found.name = animset.pack_name(skeleton, sources)
            found.paths = animset.node_paths(nif, found, local_transform)
        _worker_sets[key] = found
    return _worker_sets[key]


def _pack_set_worker(job: tuple[str, tuple[str, ...]]) -> dict:
    """Converts one animation set for the pack."""
    try:
        found = _animation_set(*job)
        return {"name": animset.pack_name(*job), "gan": animset.pack_set(found) if found else None}
    except (OSError, KeyError, ValueError, NifError) as e:
        return {"name": animset.pack_name(*job), "error": str(e)}


def _pack_model_worker(job: tuple[str, list[str], bool]) -> dict:
    """Converts one model for the pack: its .gmd bytes and the textures it
    names (output path -> game file), or what went wrong. job: the model's
    game path, the .kf files of the creature drawn with it (actors.py), in
    OpenMW's order, if any, and whether a creature is drawn with it: then it
    gets no collision triangles (OpenMW's actors collide by their box)."""
    name, kf_names, actor_model = job
    assert _worker_vfs is not None
    missing: list[str] = []
    sources: dict[str, str] = {}
    try:
        nif = read_nif(_worker_vfs.read(name), name)
        attach = node_position(nif, "AttachLight")  # where a light hangs, if it's a lamp
        flat = flatten_model(nif, _animation_set(name, kf_names) if kf_names else None)
        if not flat.shapes:
            return {"name": name, "empty": True, "attach": attach}
        model = build_model(
            flat,
            functools.partial(
                _output_texture_path, vfs=_worker_vfs, missing=missing, sources=sources
            ),
        )
        if actor_model:
            collision = {"none": "an actor (its box collides)", "triangles": 0, "bytes": 0}
        else:
            collision = attach_collision(model, nif)
    except (NifError, MeshError, ValueError) as e:
        return {"name": name, "error": str(e)}
    return {
        "name": name,
        "rel": gtx_path(name)[: -len(".gtx")] + ".gmd",
        "gmd": write_gmd(model),
        "set": (name, tuple(kf_names)) if model.set_name else None,
        "collision": collision,
        "textures": model.textures,
        "sources": sources,
        "missing": missing,
        "attach": attach,
    }


# A worker's part files, read and flattened once for every NPC wearing them.
_worker_parts: dict[str, attach.PartFile | None] = {}
WORKER_PARTS = 512  # the most kept (the game's NPCs wear about 1,100)


def _part_file(name: str) -> attach.PartFile | None:
    assert _worker_vfs is not None
    if name not in _worker_parts:
        if len(_worker_parts) >= WORKER_PARTS:
            _worker_parts.pop(next(iter(_worker_parts)))
        try:
            _worker_parts[name] = attach.part_file(read_nif(_worker_vfs.read(name), name))
        except (OSError, KeyError, NifError, MeshError):
            _worker_parts[name] = None
    return _worker_parts[name]


def _pack_npc_worker(job: tuple[str, npcs.Look]) -> dict:
    """Converts one NPC look for the pack: its skeleton wearing its parts
    (attach.py), as _pack_model_worker's result."""
    rel, look = job
    assert _worker_vfs is not None
    missing: list[str] = []
    sources: dict[str, str] = {}
    try:
        skeleton = read_nif(_worker_vfs.read(look.skeleton), look.skeleton)
        parts = []
        for part in look.parts:
            found = _part_file(part.model)
            if found is None:
                missing.append(part.model)
            else:
                parts.append((found, part.bone, part.filter))
        flat = attach.dress(skeleton, _animation_set(look.skeleton, look.sources), parts)
        if not flat.shapes:
            return {"name": rel, "empty": True}
        model = build_model(
            flat,
            functools.partial(
                _output_texture_path, vfs=_worker_vfs, missing=missing, sources=sources
            ),
        )
    except (OSError, KeyError, NifError, MeshError, ValueError) as e:
        return {"name": rel, "error": str(e)}
    return {
        "name": rel,
        "rel": rel,
        "gmd": write_gmd(model),
        "set": (look.skeleton, look.sources) if model.set_name else None,
        "collision": {"none": "an actor (its box collides)", "triangles": 0, "bytes": 0},
        "textures": model.textures,
        "sources": sources,
        "missing": missing,
        "attach": None,
    }


def _pack_texture_worker(job: tuple[str, str, int]) -> dict:
    """Converts one texture for the pack."""
    out_name, source, max_size = job
    assert _worker_vfs is not None
    try:
        image = read_dds(_worker_vfs.read(source), source)
        tex, _warnings = convert(image, max_size=max_size)
    except TextureError as e:
        return {"name": out_name, "error": str(e)}
    return {"name": out_name, "gtx": write_gtx(tex), "cutout": _is_cutout(tex)}


def _paint_canvas(
    writer,
    world,
    model_textures: dict,
    bounds: dict,
    attach_points: dict,
    solid_boxes: dict,
    max_size: int,
) -> dict:
    """canvas.py's picture on one placed painting: a copy of its model with
    the canvas's texture renamed to the picture. Returns build_cells'
    models_for (that object -> the copy)."""
    spot = canvas.pick(model_textures, cells.placements_by_model(world))
    if spot is None:
        return {}
    taken = set(writer.files)
    texture = canvas.free_name(spot.texture, taken)
    model = canvas.free_name(spot.model, taken)
    writer.add(model, rename_gmd_texture(writer.files[spot.model], spot.texture, texture))
    writer.add(texture, canvas.texture(writer.files.get(normalize(spot.texture)), max_size))
    bounds[normalize(model)] = bounds[spot.model]
    for of_model in (attach_points, solid_boxes):
        if spot.model in of_model:
            of_model[normalize(model)] = of_model[spot.model]
    if os.environ.get("GUAR_CANVAS"):
        x, y, z = spot.pos
        print(
            f'canvas: {spot.model} in {spot.cell} at {x:.0f} {y:.0f} {z:.0f}: coc "{spot.cell}"',
            file=sys.stderr,
        )
    return {(spot.cell, spot.ref): normalize(model)}


def _is_cutout(tex) -> bool:
    """A 1-bit cut-out: CMPR with transparent texels."""
    return tex.has_alpha and tex.format_name == "CMPR"


def _converter_version() -> str:
    try:  # a release's setup program: CI writes the version in
        from release_version import VERSION  # type: ignore[import-not-found]

        return VERSION
    except ImportError:
        pass
    try:
        import subprocess

        out = subprocess.run(
            ["git", "describe", "--always", "--dirty"],
            cwd=Path(__file__).resolve().parent,
            capture_output=True,
            text=True,
            timeout=10,
        )
        return out.stdout.strip() or "unknown"
    except (OSError, subprocess.SubprocessError):
        return "unknown"


def cmd_pack_build(args: argparse.Namespace) -> int:
    """Converts the game's models, terrain, cells, and the textures they
    use into one pack file."""
    resolved = resolve_game(args)
    if not confirm_profile(resolved, args):
        return 1
    return build_pack(resolved, Path(args.out), args.models, args.max_size)


def build_pack(resolved: Resolved, out: Path, models: list[str] | None, max_size: int) -> int:
    """pack build's work, for the files resolved: writes the pack to out."""
    vfs = vfs_for(resolved)
    if models:
        names = [model_game_path(m, vfs) for m in models]
    else:
        names = [n for n in vfs.names() if n.startswith("meshes\\") and n.endswith(".nif")]
    start = time.time()
    writer = PackWriter()
    model_list: list[str] = []
    bounds: dict[str, tuple] = {}  # model pack name -> bounding sphere, for the cells
    skinned: set[str] = set()  # model pack names of skinned models (actors using them wait)
    attach_points: dict[str, tuple] = {}  # model pack name -> its AttachLight node
    solid_boxes: dict[str, tuple] = {}  # model pack name -> the box round its collision
    textures: dict[str, str] = {}  # output .gtx path -> game file
    missing: dict[str, str] = {}  # texture name -> a model that names it
    not_dds: dict[str, str] = {}
    errors: list[dict] = []
    empty = 0
    collision_models = collision_triangles = collision_bytes = 0
    no_collision: dict[str, int] = {}  # why -> models
    gmds: dict[str, bytes] = {}  # model pack name -> .gmd, added once textures are known
    model_textures: dict[str, list[str]] = {}  # model pack name -> its textures (for canvas)
    cutouts: set[str] = set()  # textures that became 1-bit cut-outs
    animated: set[str] = set()  # model pack names of actors' models, with an animation set
    sets: set[tuple[str, tuple[str, ...]]] = set()  # those sets: (skeleton, its .kf files)

    content_files = [ContentFile.load(p) for p in resolved.content]
    world = merge(content_files)
    # Creatures: the model OpenMW draws each with, and what it's animated by.
    creatures = actors.Creatures(world, vfs)
    kfs_of = creatures.sources()
    creature_models = {c.model for c in creatures.by_id.values()}
    jobs = [(n, kfs_of.get(n, []), n in creature_models) for n in names]

    # NPCs: each look a placed NPC has, a model of its own (npcs.py).
    people = npcs.Npcs(world, vfs)
    looks = sorted(people.looks(world).items()) if not models else []

    with concurrent.futures.ProcessPoolExecutor(
        initializer=_worker_init, initargs=(resolved,)
    ) as pool:
        converted = itertools.chain(
            pool.map(_pack_model_worker, jobs, chunksize=16),
            pool.map(_pack_npc_worker, looks, chunksize=8),
        )
        total = len(jobs) + len(looks)
        for i, r in enumerate(converted, 1):
            if i % 1000 == 0 or i == total:
                print(f"  {i}/{total} models...", file=sys.stderr)
            if "error" in r:
                errors.append(r)
                continue
            rel = r.get("rel") or gtx_path(r["name"])[: -len(".gtx")] + ".gmd"
            if r.get("attach") is not None:
                attach_points[normalize(rel)] = r["attach"]
            if r.get("empty"):
                empty += 1
                continue
            gmds[rel] = r["gmd"]
            model_list.append(rel)
            col = r["collision"]
            if col["none"]:
                why = col["none"].split(" (")[0]
                no_collision[why] = no_collision.get(why, 0) + 1
            else:
                collision_models += 1
                collision_triangles += col["triangles"]
                collision_bytes += col["bytes"]
            bounds[normalize(rel)] = cells.model_bounds(r["gmd"])
            if (box := solids.model_box(r["gmd"])) is not None:
                solid_boxes[normalize(rel)] = box
            if cells.model_skinned(r["gmd"]):
                skinned.add(normalize(rel))
            if r["set"]:
                animated.add(normalize(rel))
                sets.add(r["set"])
            for tex in r["missing"]:
                missing.setdefault(tex, r["name"])
            for out_name, source in r["sources"].items():
                if not source.endswith(".dds"):
                    not_dds.setdefault(out_name, source)
                else:
                    textures.setdefault(out_name, source)
                    model_textures.setdefault(normalize(rel), []).append(out_name)

        # What the actors play, once for all the models that share it.
        set_bytes = 0
        for r in pool.map(_pack_set_worker, sorted(sets), chunksize=1):
            if "error" in r:
                errors.append(r)
            else:
                writer.add(r["name"], r["gan"])
                set_bytes += len(r["gan"])

        # Terrain: every exterior cell's land, and its ground textures.
        terrain_start = time.time()

        def terrain_texture(name: str) -> str | None:
            found = find_texture(name, vfs)
            if found is None:
                return None
            if found.endswith(".dds"):
                textures.setdefault(gtx_path(found), found)
            return gtx_path(found)

        terrain_files = terrain.build_terrain(world, content_files, terrain_texture)

        # The player's collision box, from the skeleton OpenMW gives NPCs.
        player_box = None
        try:
            player_box = actor_box(read_nif(vfs.read(PLAYER_MODEL), PLAYER_MODEL))
        except (OSError, KeyError, NifError):
            pass
        # Where the first-person camera is: the first-person skeleton's head.
        eye = first_person_eye(vfs, world)
        writer.add(ACTORS_NAME, actors_list(player_box, movement_gmsts(world), eye_line(eye)))
        for t in terrain_files:
            writer.add(t.pack_name, t.data)
        terrain_seconds = time.time() - terrain_start

        jobs = [(gtx, src, max_size) for gtx, src in sorted(textures.items())]
        for i, r in enumerate(pool.map(_pack_texture_worker, jobs, chunksize=16), 1):
            if i % 1000 == 0 or i == len(jobs):
                print(f"  {i}/{len(jobs)} textures...", file=sys.stderr)
            if "error" in r:
                errors.append(r)
            else:
                writer.add(r["name"], r["gtx"])
                if r["cutout"]:
                    cutouts.add(normalize(r["name"]))

    # Blended batches whose texture became a cut-out are drawn as cut-outs.
    tested = 0
    for rel, gmd in gmds.items():
        gmd, changed = test_blended_cutouts(gmd, lambda t: normalize(t) in cutouts)
        writer.add(rel, gmd)
        tested += changed

    if errors:
        # Content policy rule 6: never half-build.
        for r in errors[:20]:
            print(f"FAIL {r['name']}: {r['error']}")
        print(f"error: {len(errors)} files failed; no pack written", file=sys.stderr)
        return 1

    # Cells: the placed objects whose models are in the pack.
    cells_start = time.time()
    fallback, _ini_path, _from_ini = ini.load(resolved.base)
    models_for = _paint_canvas(
        writer, world, model_textures, bounds, attach_points, solid_boxes, max_size
    )
    cell_files = [
        c
        for c in cells.build_cells(
            world,
            bounds,
            attach_points,
            fallback,
            models_for,
            skinned,
            creatures,
            animated,
            people,
            solid_boxes,
        )
        if c.models or c.scripted
    ]
    for c in cell_files:
        writer.add(c.pack_name, c.data)
    writer.add(cells.CELLS_LIST_NAME, cells.cells_list(cell_files))
    writer.add(cells.EXTERIOR_NAMES_NAME, cells.exterior_names(world, cell_files))
    # The game's bitmap fonts, for the Wii's text.
    fonts, font_notes = font.game_fonts(vfs, fallback)
    for pack_name, gfn, _info in fonts:
        writer.add(pack_name, gfn)
    # Morrowind.ini's text colors, for the menus.
    writer.add(font.FONT_COLORS_NAME, font.font_colors(fallback))
    # The menu fonts the Options menu offers (a Wii-specific choice).
    menu_fonts, menu_font_notes = font.menu_fonts(vfs)
    for pack_name, gfn, _info in menu_fonts:
        writer.add(pack_name, gfn)
    # The loading screen's splash pictures (OpenMW's splash/ folder).
    splashes, splash_notes = [], []
    found = splash.find(vfs.names())
    for name, pack_name in zip(found, splash.pack_names(found)):
        try:
            splashes.append((pack_name, splash.convert(name, vfs.read(name))))
        except splash.SplashError as e:
            splash_notes.append(f"{name}: {e}")
    for pack_name, gtx in splashes:
        writer.add(pack_name, gtx)
    if splashes:
        writer.add(splash.LIST_NAME, splash.splash_list([n for n, _g in splashes]))
    # The interface's window pieces (OpenMW's MyGUI skins, the game's textures).
    vfs_names = set(vfs.names())
    ui_pieces, ui_missing = uiskin.build(vfs_names, vfs.read)
    for pack_name, gtx in ui_pieces:
        writer.add(pack_name, gtx)
    # The scripts, compiled by OpenMW's compiler (scriptc), and the globals.
    compiled_scripts: dict[str, bytes] = {}
    script_results: list = []
    script_error = None
    scriptc = scripts.find_scriptc()
    if scriptc is not None:
        try:
            script_results, _ = scripts.compile_all(world, scriptc, None, compiled_scripts)
        except (RuntimeError, OSError) as e:
            # Leave the scripts out rather than lose the whole build.
            script_error, compiled_scripts, script_results = str(e), {}, []
        for name, gsc in compiled_scripts.items():
            writer.add(scripts.pack_name(name), gsc)
    function_table: list = []
    if compiled_scripts:
        try:
            function_table = scripts.functions(scriptc)
            writer.add(scripts.FUNCTIONS_NAME, scripts.functions_list(function_table))
        except (RuntimeError, OSError):
            function_table = []  # an older scriptc: the Wii names functions by number
    # The dialogue, by who can say it, and what the responses do, compiled.
    talk_files, talk, talk_error = {}, None, None
    if compiled_scripts:
        try:
            talk_files, talk = dialogue.build(
                world, lambda jobs: scripts.compile_results(world, scriptc, jobs)
            )
        except (RuntimeError, OSError) as e:
            talk_error = str(e)
    if talk is None:
        talk_files, talk = dialogue.build(world)
    for pack_name, data in talk_files.items():
        writer.add(pack_name, data)
    writer.add(gamesettings.GMST_NAME, gamesettings.settings(world))
    things, holding = items.build(world)
    writer.add(items.ITEMS_NAME, things)
    writer.add(scripts.GLOBALS_NAME, scripts.globals_list(world))
    starts = scripts.start_scripts(world)
    writer.add(scripts.START_SCRIPTS_NAME, starts)
    writer.add(scripts.STARTED_SCRIPTS_NAME, scripts.started_scripts(starts, compiled_scripts))
    writer.add(scripts.SCRIPT_IDS_NAME, scripts.script_ids(world))
    far = farrefs.far_refs(world)
    writer.add(farrefs.FARREFS_NAME, far)
    parts, sent_off, too_long = farparts.far_parts(world, cell_files)
    writer.add(farparts.FARPARTS_NAME, parts)
    placed = sum(len(p) for c in cell_files for p in c.models.values())
    lights = sum(len(c.lights) for c in cell_files)
    cells_seconds = time.time() - cells_start

    model_list.sort()
    info = [
        "Guar pack",
        f"built: {time.strftime('%Y-%m-%d %H:%M UTC', time.gmtime())}",
        f"converter: {_converter_version()}",
        f"profile: {resolved.profile.name}",
        *(f"content: {p.name}" for p in resolved.content),
        *(f"archive: {p.name}" for p in resolved.archives),
        *(f"data: {d}" for d in resolved.data_dirs[1:]),
        f"models: {len(model_list)}",
        f"textures: {len(textures)}",
        f"cells: {len(cell_files)}",
        f"terrain: {len(terrain_files)}",
        *(
            f"font: {n} is OpenMW's {i['name']}"
            if i.get("stand_in")
            else f"font: {n} from {i['name']}.fnt"
            for n, _g, i in fonts
        ),
        f"menu fonts: {len(menu_fonts)}",
        f"splash: {len(splashes)}",
        f"ui: {len(ui_pieces)}",
        f"scripts: {len(compiled_scripts)}",
        "",
    ]
    writer.add(INFO_NAME, "\n".join(info).encode("utf-8"))
    writer.add(MODELS_NAME, "".join(m + "\n" for m in model_list).encode("utf-8"))
    writer.write(out)

    elapsed = time.time() - start
    print(
        f"wrote {out}: {len(model_list)} models, {len(textures)} textures, "
        f"{human_size(out.stat().st_size)} in {elapsed:.0f} s"
    )
    print(f"  models with nothing to draw yet (particles, lines): {empty}")
    print(f"  terrain: {len(terrain_files)} exterior cells, in {terrain_seconds:.0f} s")
    interiors = sum(c.interior for c in cell_files)
    print(
        f"  cells: {interiors} interiors and {len(cell_files) - interiors} exteriors, "
        f"{placed} placed objects and {lights} lights, in {cells_seconds:.0f} s; "
        f"{sum(c.skipped for c in cell_files)} more objects wait for their models to convert "
        "(NPCs, effects)"
    )
    print(
        f"  levelled creatures: {sum(c.levelled for c in cell_files)} stand where the game places "
        f"lists of them, picked for level {actorstats.PLAYER_LEVEL}"
    )
    snowy = sum(c.snowy for c in cell_files)
    print(
        f"  snowy: {snowy} exteriors in regions with snow or blizzards "
        "(the Wii sees less far near them: view.short_distance)"
    )
    print(
        f"  cut-outs: {tested} blended batches with 1-bit cut-out textures drawn as "
        "alpha-tested (with the solid ones, writing depth)"
    )
    print(
        f"  collision: {collision_models} models, {collision_triangles} triangles, "
        f"{human_size(collision_bytes)}; without: "
        + (", ".join(f"{n} {why}" for why, n in sorted(no_collision.items())) or "none")
    )
    print(
        f"  animations: {len(sets)} sets for {len(animated)} actors' models, "
        f"{human_size(set_bytes)}; path grids: {len(pathgrids.grids(world))} cells"
    )
    if player_box is not None:
        print(
            "  player: a box of half extents "
            + " x ".join(f"{e:.1f}" for e in player_box[0])
            + f" (from {PLAYER_MODEL})"
        )
    else:
        print(f"  player: no box in {PLAYER_MODEL}; the Wii uses its own")
    if eye is not None:
        where = f"at the start of idle in {eye.animation}" if eye.animation else "unposed"
        print(
            f"  player: eye {eye.head[2]:.1f} above the feet, {eye.head[1]:.1f} forward "
            f"({eye.node} of {eye.skeleton} {where}; {eye.body.race or 'no player record'}, "
            f"height {eye.body.height:.2f}); neck {eye.head[2] - eye.neck[2]:.1f} below it"
        )
        if eye.idle_range is not None:
            print(
                f"  player: idle moves the eye between {eye.idle_range[0]:.1f} and "
                f"{eye.idle_range[1]:.1f} (the Wii keeps the start)"
            )
    else:
        print("  player: no first-person skeleton with a head; the Wii's eye is 110 up")
    for pack_name, gfn, i in fonts:
        if i.get("stand_in"):
            print(
                f"  font: {pack_name} is OpenMW's {i['name']}, size {i['size']:g}, "
                f"{human_size(len(gfn))}"
            )
            continue
        print(
            f"  font: {pack_name} from {i['name']}.fnt, size {i['size']:g}: {i['glyphs']} "
            f"glyphs from a {i['source'][0]} x {i['source'][1]} texture into "
            f"{i['atlas'][0]} x {i['atlas'][1]} IA4, {human_size(len(gfn))}"
        )
    if scriptc is None and getattr(sys, "frozen", False):
        print("  scripts: none in the pack: the script compiler isn't in this setup program")
    elif scriptc is None:
        print("  scripts: none in the pack: build the compiler with `make scriptc`")
    elif script_error is not None:
        print(
            f"  scripts: none in the pack: the compiler failed ({script_error}); "
            "rebuild it with `make scriptc`"
        )
    else:
        failed = sum(not r.ok for r in script_results)
        size = sum(len(g) for g in compiled_scripts.values())
        print(
            f"  scripts: {len(compiled_scripts)} compiled ({human_size(size)}); {failed} failed "
            "to compile, as in OpenMW (guarconv scripts check lists them)"
        )
        have = scripts.guar_functions(function_table) if function_table else None
        if have is not None:
            c = scripts.coverage(compiled_scripts, function_table, have)
            print(
                f"  script functions: the scripts call {c['used']}, Guar has {c['have']}; "
                f"{c['complete']} of {c['scripts']} scripts call only those"
                + (" (guarconv scripts check lists the rest)" if c["missing"] else "")
            )
    print(
        f"  dialogue: {talk.topics} topics, {talk.speakers} people and creatures who talk; "
        f"{talk.general} responses for whoever fits, {talk.own} for someone by name, "
        f"{human_size(sum(len(d) for d in talk_files.values()))}; "
        f"{talk.quests} quests, {talk.entries} journal entries"
    )
    if talk_error is not None:
        print(f"  dialogue: what it does isn't in the pack: {talk_error}")
    elif compiled_scripts:
        print(
            f"  dialogue: {talk.results} responses do something; {talk.failed} of those "
            "don't compile, as in OpenMW"
        )
    print(
        f"  items: {holding.items}, in {holding.lists} random lists and on {holding.holders} "
        f"people, creatures and containers ({human_size(len(things))})"
        + (f"; {holding.unknown} that aren't there left out" if holding.unknown else "")
    )
    far_count = struct.unpack_from(">I", far, 8)[0]
    print(
        f"  objects scripts name, for finding them outside the active cells: {far_count} "
        f"({human_size(len(far))})"
    )
    print(
        f"  people and creatures scripts send somewhere: {sent_off} ({human_size(len(parts))})"
        + (f"; too long for it: {', '.join(sorted(too_long))}" if too_long else "")
    )
    for note in font_notes:
        print(f"  font: {note}")
    print(
        f"  menu fonts: {len(menu_fonts)} for Options to choose from "
        f"({', '.join(i['name'] for _n, _g, i in menu_fonts)}), "
        f"{human_size(sum(len(g) for _n, g, _i in menu_fonts))}"
    )
    for note in menu_font_notes:
        print(f"  menu font: {note}; Options doesn't offer it")
    print(
        f"  splash: {len(splashes)} loading-screen pictures, 640 x 480 RGB565, "
        f"{human_size(sum(len(g) for _n, g in splashes))}"
        + ("" if splashes else " (none under Splash: the loading screen is plain)")
    )
    for note in splash_notes:
        print(f"  splash: left out {note}")
    print(
        f"  ui: {len(ui_pieces)} window pieces, "
        f"{human_size(sum(len(g) for _n, g in ui_pieces))}"
        + (f"; {len(ui_missing)} the game hasn't, drawn plain" if ui_missing else "")
    )
    if missing:
        print(f"  textures named by models but missing from the game: {len(missing)}")
    for source in sorted(not_dds.values())[:10]:
        print(f"  not converted (only DDS textures convert so far): {source}")
    return 0


def cmd_music_build(args: argparse.Namespace) -> int:
    """Converts the game's music (MP3) for the Wii, with ffmpeg."""
    resolved = resolve_game(args)
    if not confirm_profile(resolved, args):
        return 1
    try:
        ffmpeg = music.find_ffmpeg(args.ffmpeg)
    except music.MusicError as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    return build_music(resolved, Path(args.out), ffmpeg)


def build_music(resolved: Resolved, out_dir: Path, ffmpeg: str) -> int:
    """music build's work: the tracks into out_dir/music, with their list."""
    vfs = vfs_for(resolved)
    found = music.tracks(vfs.names())
    if not found:
        print("error: no music in the game data (Data Files/Music/*/*.mp3)", file=sys.stderr)
        return 1
    start = time.time()

    def convert(item):
        kind, name = item
        try:
            return kind, name, music.encode(vfs.read(name), ffmpeg), None
        except music.MusicError as e:
            return kind, name, None, str(e)

    written, failed, size = [], 0, 0
    workers = os.cpu_count() or 2
    with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as pool:
        for i, (kind, name, wav, error) in enumerate(pool.map(convert, found), 1):
            if error:
                print(f"FAIL {name}: {error}")
                failed += 1
                continue
            rel = music.output_name(name)
            target = out_dir / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            data = music.write_gmu(wav)
            target.write_bytes(data)
            size += len(data)
            seconds = wav.samples / wav.rate
            written.append((kind, rel, seconds))
            print(f"  {i}/{len(found)} {name}: {seconds:.0f} s, {human_size(len(data))}")
    if failed:
        print(f"error: {failed} tracks failed; the list isn't written", file=sys.stderr)
        return 1
    (out_dir / music.LIST_NAME).write_text(music.music_list(written), encoding="utf-8")
    kinds = defaultdict(int)
    for kind, _rel, _seconds in written:
        kinds[kind] += 1
    summary = ", ".join(f"{n} {kind}" for kind, n in sorted(kinds.items()))
    print(
        f"wrote {len(written)} tracks ({summary}) to {out_dir / 'music'}: "
        f"{human_size(size)} in {time.time() - start:.0f} s"
    )
    return 0


def _install_pack(resolved: Resolved, out: Path, recommended: bool) -> tuple[int, Resolved]:
    """The install's pack. Should a build with the recommended mods fail
    (a mod's file the converter can't take: it writes no pack, rule 6),
    the game alone is built instead, so they can never stop an install.
    Returns the status and what was built."""
    try:
        status = build_pack(resolved, out, None, 512)
    except Exception as e:  # anything a mod's files could set off
        if not recommended:
            raise
        print(f"warning: building with the recommended mods failed: {e}")
        status = 1
    if status == 0 or not recommended:
        return status, resolved
    print("warning: the build with the recommended mods failed; building the game alone instead")
    alone = resolve(load_profile(None), resolved.base)
    return build_pack(alone, out, None, 512), alone


def _recommended_profile(args: argparse.Namespace, interactive: bool) -> tuple[str | None, bool]:
    """The profile an install builds with, and whether it's the recommended
    set the player just said yes to (optin.py): offered with one question
    when nobody named a profile; --recommended takes it without asking.
    If its download fails, the build goes on with the game alone."""
    if args.profile is not None or not (interactive or args.recommended):
        return args.profile, False
    if not args.recommended and not _ask(optin.QUESTION, True, interactive):
        return args.profile, False
    try:
        return str(optin.ensure_recommended()), True
    except optin.OptInError as e:
        print(f"warning: the recommended mods didn't download ({e}); going on without them")
        return args.profile, False


def _ask(question: str, default: bool, interactive: bool) -> bool:
    """A yes-or-no question; without someone to answer, the default."""
    if not interactive:
        return default
    answer = input(f"{question} [{'Y/n' if default else 'y/N'}] ").strip().lower()
    return default if not answer else answer in ("y", "yes")


def _drive_folder(text: str) -> Drive | None:
    path = Path(text.strip().strip('"')).expanduser()
    if not path.is_dir():
        print(f"error: {path} isn't a folder", file=sys.stderr)
        return None
    return describe_path(path)


def _pick_drive(args: argparse.Namespace, interactive: bool) -> Drive | None:
    """The drive to write to: --drive, one of the removable drives, or (when
    someone can answer) a folder typed in: some card readers don't say
    they're removable."""
    if args.drive:
        return _drive_folder(args.drive)
    drives = find_drives()
    if not drives and not interactive:
        print(
            "error: no SD card or USB drive found. Plug one in (and open it in the file "
            "manager, so it's mounted), then run this again; or give its folder with --drive.",
            file=sys.stderr,
        )
        return None
    if drives:
        print("SD cards and USB drives:")
        for i, d in enumerate(drives, 1):
            print(f"  {i}. {d.describe()}")
    if not interactive:
        if len(drives) > 1:
            print("error: more than one: choose with --drive", file=sys.stderr)
            return None
        return drives[0]
    if not drives:
        print("No SD card or USB drive found. Plug one in (on Linux, open it in the file manager).")
    choice = f"its number (1-{len(drives)}) or " if drives else ""
    while True:
        answer = input(f"Which drive? Type {choice}its folder, or Enter to stop: ").strip()
        if not answer:
            return None
        if answer.isdigit() and 1 <= int(answer) <= len(drives):
            return drives[int(answer) - 1]
        drive = _drive_folder(answer)
        if drive is not None:
            return drive


def cmd_install(args: argparse.Namespace) -> int:
    """Guar and the converted game onto an SD card or USB drive, ready for
    the Wii: what a player runs (guarconv with no arguments asks the way)."""
    interactive = sys.stdin.isatty() and not args.yes
    print("Guar setup: puts Guar and your Morrowind onto an SD card or USB drive for the Wii.\n")

    # Morrowind: found, or asked for.
    data = args.data
    while True:
        try:
            base, how = data_files(data)
            break
        except InstallError as e:
            if not interactive:
                raise
            print(e if data else "Couldn't find Morrowind on this computer by itself.")
            data = input("Morrowind's folder (or its Data Files), or Enter to stop: ")
            data = data.strip().strip('"')
            if not data:
                return 1
    print(f"Morrowind: {base}" + ("" if how == "--data" else f" (found: {how})"))
    profile, chose_recommended = _recommended_profile(args, interactive)
    resolved = resolve(load_profile(profile), base)
    if not confirm_profile(resolved, args, asked=chose_recommended):
        return 1

    files = drivesetup.app_files()
    if files is None:
        print(
            "error: no Guar build to put on the drive: run this from the release's folder "
            "(beside its apps/guar), or build Guar first (make)",
            file=sys.stderr,
        )
        return 1

    drive = _pick_drive(args, interactive)
    if drive is None:
        return 1
    if drive.filesystem and not drive.fat:
        print(
            f"warning: {drive.path} is {drive.filesystem.upper()}; the Wii's Homebrew Channel "
            "only reads FAT32 (format it as FAT32 first)"
        )
        if not _ask("Use it anyway?", False, interactive):
            return 1
    if drive.free < drivesetup.MIN_FREE:
        print(
            f"warning: only {drive.free / 1e6:.0f} MB free on {drive.path}; "
            f"Guar needs about {drivesetup.MIN_FREE / 1e6:.0f} MB"
        )
    music_wanted = not args.no_music
    ffmpeg = None
    if music_wanted:
        try:
            ffmpeg = music.find_ffmpeg(None)
        except music.MusicError:
            print("note: no ffmpeg, so no music (install ffmpeg and run this again for it)")
    if not _ask(
        f"Write Guar to {drive.path}? It replaces {drivesetup.APP_FOLDER.as_posix()} and "
        f"{drivesetup.PACK.as_posix()} there.",
        True,
        interactive,
    ):
        return 1

    target = drivesetup.copy_app(files, drive.path)
    print(f"Guar's app: {target}")
    status, resolved = _install_pack(resolved, drive.path / drivesetup.PACK, chose_recommended)
    if status != 0:
        return 1
    if ffmpeg:
        print("The music:")
        if build_music(resolved, drive.path / drivesetup.DATA_FOLDER, ffmpeg) != 0:
            print("warning: the music didn't convert; Guar runs without it")
    print("Writing everything out to the drive...")
    drivesetup.sync()
    print(
        f"\nDone. Eject {drive.path} safely, put it in the Wii, open the Homebrew Channel "
        "and choose Guar."
    )
    return 0


def cmd_pack_info(args: argparse.Namespace) -> int:
    reader = PackReader(args.file)
    info = reader.find(INFO_NAME)
    if info is not None:
        print(reader.read(INFO_NAME).decode("utf-8").rstrip())
    sizes: dict[str, list[int]] = defaultdict(list)
    for e in reader.entries:
        sizes[e.name.rsplit(".", 1)[-1] if "." in e.name else "other"].append(e.size)
    print(f"{len(reader.entries)} files, {human_size(reader.path.stat().st_size)}:")
    for kind, values in sorted(sizes.items(), key=lambda kv: -sum(kv[1])):
        print(f"  .{kind:<5} {len(values):>6} files  {human_size(sum(values)):>10}")
    return 0


def cmd_pack_list(args: argparse.Namespace) -> int:
    for e in sorted(PackReader(args.file).entries, key=lambda e: e.name):
        if not args.match or args.match.lower() in e.name:
            print(f"{e.size:>10}  {e.name}")
    return 0


def cmd_pack_collision(args: argparse.Namespace) -> int:
    """What a cell's placed objects collide with, from the pack alone: each
    model's collision triangles (or why there are none), and the objects
    near where the cell starts (an interior's door destination)."""
    from collision import SECTION_HEADER
    from mesh import GMD_HEADER, GMD_VERSION, GMD_VERSION_ANIMATED, GMD_VERSION_SKINNED

    reader = PackReader(args.file)
    if not reader.find(cells.CELLS_LIST_NAME):
        print(f"{args.file} has no cells: build it with pack build")
        return 1
    wanted = args.cell.lower()
    rows = [
        line.split("\t")
        for line in reader.read(cells.CELLS_LIST_NAME).decode("latin-1").splitlines()
        if line.count("\t") == 2
    ]
    match = [r for r in rows if r[2].lower() == wanted] or [
        r for r in rows if wanted in r[2].lower()
    ]
    if not match:
        print(f"no cell named like {args.cell!r} (interiors by name, exteriors as x,y)")
        return 1
    kind, pack_name, label = match[0]
    gcl = cells.read_gcl(reader.read(pack_name))
    start = gcl["start"]
    print(
        f"{label} ({pack_name}): {len(gcl['refs'])} placed objects; starts at "
        + " ".join(f"{c:.0f}" for c in start)
    )
    with_collision = without = 0
    rows_out = []
    near = []
    for model, first, count in gcl["models"]:
        entry = reader.find(model)
        tris, why = 0, ""
        if entry is None:
            why = "model not in the pack"
        else:
            data = reader.read(model)
            fields = GMD_HEADER.unpack_from(data)
            if fields[1] not in (GMD_VERSION, GMD_VERSION_SKINNED, GMD_VERSION_ANIMATED):
                why = f"old .gmd version {fields[1]} (build the pack again)"
            elif not fields[19]:
                why = "none"
            else:
                section = SECTION_HEADER.unpack_from(data, fields[18])
                tris = section[9]
        ids = gcl["ids"][first : first + count]
        if tris and all(i[2] & cells.REF_ID_NO_COLLISION for i in ids):
            tris, why = 0, "items (OpenMW gives them none)"
        if tris:
            with_collision += count
        else:
            without += count
        rows_out.append((model, count, tris, why))
        for ref in gcl["refs"][first : first + count]:
            center, radius = ref[12:15], ref[15]
            dx, dy = center[0] - start[0], center[1] - start[1]
            if (dx * dx + dy * dy) ** 0.5 < radius + 200:
                near.append((model, center, radius, tris))
    for model, count, tris, why in sorted(rows_out, key=lambda r: (r[2] == 0, r[0])):
        what = f"{tris} triangles" if tris else f"no collision: {why}"
        print(f"  {count:>4} x {model}: {what}")
    print(f"objects with collision: {with_collision}; without: {without}")
    print("near the start (sphere reaching within 200 units across):")
    for model, center, radius, tris in near:
        print(
            f"  {model}: middle at {center[0]:.0f} {center[1]:.0f} {center[2]:.0f}, "
            f"radius {radius:.0f}, z {center[2] - radius:.0f} to {center[2] + radius:.0f}, "
            + (f"{tris} triangles" if tris else "no collision")
        )
    return 0


# ---- budget ------------------------------------------------------------------------

WATCH_CELLS = ("vivec", "balmora", "ald-ruhn")  # the heavy cells soul.md names


def cmd_budget(args: argparse.Namespace) -> int:
    """What each cell costs the Wii: memory, draw calls, triangles."""
    resolved = resolve_game(args)
    reader = PackReader(args.pack)
    info = reader.read(INFO_NAME).decode("utf-8") if reader.find(INFO_NAME) else ""
    if f"profile: {resolved.profile.name}\n" not in info:
        print(f"warning: {args.pack} wasn't built from profile {resolved.profile.name}")
    world = merge([ContentFile.load(p) for p in resolved.content])
    models = budget.model_costs(reader)
    cells = budget.cell_costs(world, reader, _cell_label, models)
    if args.cell:
        return _budget_cell(
            world, cells, models, args.cell, args.top, reader if args.alpha else None
        )

    interiors = [c for c in cells if c.key[1] == "int"]
    exteriors = [c for c in cells if c.key[1] == "ext"]
    refs = sum(c.refs for c in cells)
    print(
        f"{len(cells)} cells ({len(interiors)} interiors, {len(exteriors)} exteriors), "
        f"{refs} placed objects: {sum(c.drawn for c in cells)} drawn, "
        f"{sum(c.not_converted for c in cells)} not converted yet (NPCs, effects), "
        f"{sum(c.no_model for c in cells)} without a model (leveled lists, markers)"
    )
    print("Not counted yet: the objects that aren't converted.")

    def stats(title, values, fmt=str):
        print(
            f"  {title:<34} median {fmt(budget.percentile(values, 0.5)):>9}   "
            f"90% {fmt(budget.percentile(values, 0.9)):>9}   max {fmt(max(values, default=0)):>9}"
        )

    print("Per cell:")
    stats("interior models and textures", [c.memory for c in interiors], human_size)
    stats("exterior 3x3 models and textures", [c.memory_3x3 for c in exteriors], human_size)
    stats("exterior cell's slot on the Wii", [c.memory_slot for c in exteriors], human_size)
    stats("draw calls", [c.draw_calls for c in cells])
    stats("exterior draw calls, 3x3", [c.draw_calls_3x3 for c in exteriors])
    stats("triangles", [c.triangles for c in cells])
    stats("exterior triangles, 3x3", [c.triangles_3x3 for c in exteriors])

    def table(title, rows, value):
        print(title)
        for c in rows[: args.top]:
            print(
                f"  {value(c):>9}  {c.draw_calls:>5} draws {c.triangles:>7} tris  {c.label:<44} "
                f"{c.command}"
            )

    table(
        "Heaviest interiors (models and textures):",
        sorted(interiors, key=lambda c: -c.memory),
        lambda c: human_size(c.memory),
    )
    table(
        "Heaviest exteriors (models and textures of the 3x3 around them):",
        sorted(exteriors, key=lambda c: -c.memory_3x3),
        lambda c: human_size(c.memory_3x3),
    )
    table(
        "Heaviest exteriors (one cell's slot on the Wii: its cell, land and actors):",
        sorted(exteriors, key=lambda c: -c.memory_slot),
        lambda c: human_size(c.memory_slot),
    )
    over_slot = [c for c in exteriors if c.memory_slot > budget.SLOT_SIZE]
    slot_mb = budget.SLOT_SIZE // (1024 * 1024)
    print(f"Exterior cells over the Wii's {slot_mb} MB slot: {len(over_slot)}")
    for c in sorted(over_slot, key=lambda c: -c.memory_slot)[: args.top]:
        print(f"  {human_size(c.memory_slot):>9}  {c.label:<44} {c.command}")
    over_cache = [c for c in cells if (c.memory_3x3 or c.memory) > budget.CACHE_SIZE]
    cache_mb = budget.CACHE_SIZE // (1024 * 1024)
    print(
        f"Over the Wii's {cache_mb} MB asset cache (an interior, or the 3x3 around an "
        f"exterior): {len(over_cache)}"
    )
    for c in sorted(over_cache, key=lambda c: -(c.memory_3x3 or c.memory))[: args.top]:
        print(f"  {human_size(c.memory_3x3 or c.memory):>9}  {c.label:<44} {c.command}")
    table(
        "Most draw calls in one cell:",
        sorted(cells, key=lambda c: -c.draw_calls),
        lambda c: human_size(c.memory_3x3 or c.memory),
    )
    print("Most draw calls in a 3x3 exterior neighborhood:")
    for c in sorted(exteriors, key=lambda c: -c.draw_calls_3x3)[: args.top]:
        print(f"  {c.draw_calls_3x3:>9} draws {c.triangles_3x3:>7} tris  {c.label:<44} {c.command}")
    watched = [c for c in cells if c.label.lower().startswith(WATCH_CELLS)]
    table(
        "Cells to watch (soul.md: Vivec, Balmora, Ald-ruhn), heaviest first:",
        sorted(watched, key=lambda c: -(c.memory_3x3 or c.memory)),
        lambda c: human_size(c.memory_3x3 or c.memory),
    )

    if args.budget_mb:
        limit = args.budget_mb * 1024 * 1024
        over = [c for c in cells if (c.memory_3x3 or c.memory) > limit]
        print(f"Over {args.budget_mb} MB: {len(over)} cells")
        for c in sorted(over, key=lambda c: -(c.memory_3x3 or c.memory))[: args.top]:
            print(f"  {human_size(c.memory_3x3 or c.memory):>9}  {c.label}")
        return 1 if over else 0
    return 0


def _budget_cell(world, cells, models, words: list[str], top: int, alpha_reader=None) -> int:
    """budget --cell: the models that make up a place's triangles."""
    try:
        key = ("CELL", "ext", int(words[0]), int(words[1])) if len(words) == 2 else None
    except ValueError:
        key = None
    if key is None:
        key = ("CELL", "int", " ".join(words).lower())
    cell = next((c for c in cells if c.key == key), None)
    if cell is None:
        print(
            f"no cell {' '.join(words)} with anything to draw (exterior: X Y; interior: its name)"
        )
        return 1
    rows = budget.models_in(cells, cell, models)
    triangles = sum(count * cost.triangles for _name, count, cost in rows)
    draws = sum(count * cost.batches for _name, count, cost in rows)
    vertices = sum(count * cost.vertices for _name, count, cost in rows)
    copies = sum(count for _name, count, _cost in rows)
    where = f"the 3x3 around {cell.label}" if key[1] == "ext" else cell.label
    print(f"Models in {where}, the most triangles first ({cell.command}):")
    print(
        f"  {triangles} triangles ({vertices} vertices sent, "
        f"{vertices / triangles if triangles else 0:.2f} a triangle) and {draws} draw calls "
        f"in {copies} placed objects"
        f"{' (all nine cells, before culling)' if key[1] == 'ext' else ''}"
    )
    _print_snow(world, cell)
    print("  triangles share  copies   each  verts/tri  draws  model")
    for name, count, cost in rows[:top]:
        share = 100 * count * cost.triangles / triangles if triangles else 0
        per = cost.vertices / cost.triangles if cost.triangles else 0
        print(
            f"  {count * cost.triangles:>9} {share:>4.0f}%  {count:>6} {cost.triangles:>6} "
            f"{per:>9.2f} {count * cost.batches:>6}  {name}"
        )
    if len(rows) > top:
        rest = sum(count * cost.triangles for _name, count, cost in rows[top:])
        print(f"  {rest:>9} in {len(rows) - top} more models (--top shows more)")
    if alpha_reader is not None:
        print("See-through parts (alpha), the models with the most triangles first:")
        for line in alphareport.report(alpha_reader, rows, top):
            print(line)
    return 0


def _print_snow(world, cell) -> None:
    """budget --cell: the place's region and its weather's snow, and how many
    cells of its 3x3 count as snowy (the Wii sees less far near those)."""
    snowy = cells.snowy_regions(world)

    def region_of(key):
        found = world.cells.get(key)
        return (found.header.string("RGNN") or "") if found else ""

    region = region_of(cell.key)
    weat = cells.region_weather(world, region) if region else None
    if not region:
        print("  region: none")
    elif weat is None or len(weat) < 10:
        print(f"  region: {region} (no snow or blizzards in its weather)")
    else:
        print(f"  region: {region}, weather: snow {weat[8]}%, blizzard {weat[9]}%")
    if cell.key[1] == "ext":
        x, y = cell.key[2:]
        near = sum(
            region_of(("CELL", "ext", x + dx, y + dy)).lower() in snowy
            for dx in (-1, 0, 1)
            for dy in (-1, 0, 1)
        )
        print(f"  snowy cells in the 3x3: {near} of 9 (any: the Wii sees view.short_distance)")


def cmd_npcs_check(args: argparse.Namespace) -> int:
    """Every dressed NPC in a pack, posed as the Wii poses it: flags pieces
    far from the bone they're tied to (floating armor), and with --sheets
    draws each look to a page of pictures to look through."""
    reader = PackReader(args.pack)
    if args.measure:
        for bone, reach in sorted(npccheck.measure(reader).items()):
            print(f'    "{bone}": {math.ceil(reach)},')
        return 0
    models = npccheck.npc_models(reader)
    if not models:
        print(f"{args.pack} has no NPC models (meshes/npcs/)")
        return 1
    print(f"checking {len(models)} NPC looks in {args.pack} ...")
    report = npccheck.check_pack(reader, models)
    wearers: dict = {}
    try:
        resolved = resolve_game(args)
        world = merge([ContentFile.load(p) for p in resolved.content])
        wearers = npccheck.who_wears(world, npcs.Npcs(world, vfs_for(resolved)), _cell_label)
    except Exception as e:  # names are a help, not the check
        print(f"(no NPC names: couldn't read the game files: {e})")
    by_model: dict[str, list] = defaultdict(list)
    for p in report.problems:
        by_model[p.model].append(p)
    for model, problems in sorted(by_model.items()):
        people = wearers.get(model, [])
        who = f"{people[0].name} ({people[0].npc_id})" if people else "(no placed NPC)"
        where = f"  {people[0].cell}: {people[0].go}" if people else ""
        more = f", and {len(people) - 1} more" if len(people) > 1 else ""
        print(f"{model}: {who}{more}{where}")
        for p in problems:
            print(f"    {p.texture} is {p.distance:.0f} from {p.bone} (at most {p.limit:.0f})")
    for model, error in report.errors:
        print(f"{model}: can't read: {error}")
    if args.sheets:
        os.makedirs(args.sheets, exist_ok=True)
        jobs = [(args.pack, m, os.path.join(args.sheets, npccheck.picture_name(m))) for m in models]
        print(f"drawing {len(jobs)} pictures to {args.sheets} ...")
        with concurrent.futures.ProcessPoolExecutor() as pool:
            for done, (model, error) in enumerate(
                pool.map(npccheck.render_one, jobs, chunksize=8), 1
            ):
                if error:
                    print(f"{model}: can't draw: {error}")
                if done % 250 == 0:
                    print(f"  {done}/{len(jobs)}")
        pages = npccheck.write_sheets(args.sheets, models, wearers, dict(by_model))
        print(f"open {os.path.join(args.sheets, pages[0])} in a browser")
    bad = len(by_model) + len(report.errors)
    print(
        f"{report.models} NPC looks: {len(by_model)} with a piece out of place, "
        f"{len(report.errors)} unreadable"
    )
    return 1 if bad else 0


def _add_game_args(p: argparse.ArgumentParser, writes: bool = False) -> None:
    p.add_argument(
        "--data",
        metavar="DIR",
        help="Morrowind's Data Files folder (default: found automatically, see data find)",
    )
    p.add_argument(
        "--profile",
        metavar="NAME",
        help="which files to use: vanilla (the default), a saved profile, or a profile file",
    )
    if writes:
        p.add_argument(
            "--yes", action="store_true", help="don't ask before building a non-vanilla profile"
        )


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(prog="guarconv", description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="command", required=True)

    bsa = sub.add_parser("bsa", help="inspect BSA archives")
    bsa_sub = bsa.add_subparsers(dest="bsa_command", required=True)

    p = bsa_sub.add_parser("list", help="list files in an archive")
    p.add_argument("archive")
    p.add_argument("--ext", help="only show files with this extension, e.g. .nif")
    p.set_defaults(func=cmd_bsa_list)

    p = bsa_sub.add_parser("stats", help="file counts and sizes by extension")
    p.add_argument("archive")
    p.set_defaults(func=cmd_bsa_stats)

    p = bsa_sub.add_parser("extract", help="extract one file")
    p.add_argument("archive")
    p.add_argument("name", help="path inside the archive (case-insensitive, / or \\)")
    p.add_argument("output")
    p.set_defaults(func=cmd_bsa_extract)

    esm = sub.add_parser("esm", help="inspect content files (.esm/.esp)")
    esm_sub = esm.add_subparsers(dest="esm_command", required=True)

    p = esm_sub.add_parser("info", help="header, masters, and record counts")
    p.add_argument("file")
    p.set_defaults(func=cmd_esm_info)

    p = esm_sub.add_parser(
        "check", help="check that files are fully understood (round trip, record IDs)"
    )
    p.add_argument("files", nargs="+", help=".esm/.esp files")
    p.set_defaults(func=cmd_esm_check)

    plugins = sub.add_parser("plugins", help="work with a load order of masters and plugins")
    plugins_sub = plugins.add_subparsers(dest="plugins_command", required=True)

    p = plugins_sub.add_parser("merge", help="apply a load order and report what each file changes")
    p.add_argument("files", nargs="*", help="content files in load order (masters first)")
    _add_game_args(p)
    p.add_argument(
        "--allow-missing-masters",
        action="store_true",
        help="warn instead of failing when a plugin's master isn't loaded",
    )
    p.add_argument(
        "--conflicts",
        type=int,
        default=20,
        metavar="N",
        help="list up to N records changed by several files (default 20)",
    )
    p.add_argument(
        "--out",
        metavar="FILE",
        help="also write the merged result as one .esp (for checking in other tools)",
    )
    p.set_defaults(func=cmd_plugins_merge)
    p.add_argument(
        "--yes", action="store_true", help="don't ask before writing a non-vanilla merge"
    )

    data = sub.add_parser("data", help="look up game data across data directories and archives")
    data_sub = data.add_subparsers(dest="data_command", required=True)

    p = data_sub.add_parser("which", help="show which directory or archive provides a file")
    p.add_argument("names", nargs="+", help="paths like textures\\tx_rock_01.dds")
    _add_game_args(p)
    p.set_defaults(func=cmd_data_which)

    p = data_sub.add_parser("uses", help="list the objects and cells that use a model")
    p.add_argument("model", help="a model like x\\ex_common_trellis_withvine.nif")
    p.add_argument("--limit", type=int, default=20, metavar="N", help="cells to list (default 20)")
    _add_game_args(p)
    p.set_defaults(func=cmd_data_uses)

    p = data_sub.add_parser(
        "start", help="where an interior starts, as OpenMW finds it, and its doors"
    )
    p.add_argument("cell", help='an interior\'s name, or part of it ("Census and Excise")')
    _add_game_args(p)
    p.set_defaults(func=cmd_data_start)

    p = data_sub.add_parser("find", help="show where Morrowind is installed")
    p.set_defaults(func=cmd_data_find)

    scr = sub.add_parser("scripts", help="the game's scripts (OpenMW's compiler: make scriptc)")
    scr_sub = scr.add_subparsers(dest="scripts_command", required=True)
    p = scr_sub.add_parser("check", help="compile every script as OpenMW does; report failures")
    p.add_argument("script", nargs="*", help="only these scripts (and show their compiler output)")
    p.add_argument("--warnings", action="store_true", help="also list scripts with warnings")
    p.add_argument(
        "--functions",
        action="store_true",
        help="list every game function the scripts call that Guar doesn't have yet",
    )
    _add_game_args(p)
    p.set_defaults(func=cmd_scripts_check)

    p = sub.add_parser("ini", help="the Morrowind.ini values a build uses (weather, light, ...)")
    p.add_argument("match", nargs="?", help="only show values whose name contains this")
    p.add_argument("--all", action="store_true", help="show every value")
    p.add_argument("--data", metavar="DIR", help="Morrowind's Data Files folder")
    p.set_defaults(func=cmd_ini_show)

    p = sub.add_parser(
        "install",
        help="put Guar and the converted game on an SD card or USB drive (the default)",
    )
    p.add_argument("--drive", metavar="DIR", help="the drive's folder (default: ask)")
    p.add_argument("--no-music", action="store_true", help="leave the music out")
    p.add_argument(
        "--recommended",
        action="store_true",
        help="build with the recommended mods (downloaded once; the setup program asks)",
    )
    _add_game_args(p, writes=True)
    p.set_defaults(func=cmd_install)

    pk = sub.add_parser("pack", help="build the pack file the Wii reads (guar.pak)")
    pk_sub = pk.add_subparsers(dest="pack_command", required=True)

    p = pk_sub.add_parser("build", help="convert the game's models and their textures into a pack")
    p.add_argument(
        "--out",
        default="converted/data/guar.pak",
        help="the pack to write (default converted/data/guar.pak; make sddata copies it)",
    )
    p.add_argument("--models", nargs="+", metavar="MODEL", help="only these models (for tests)")
    p.add_argument("--max-size", type=int, default=512, metavar="N", help="as for texture convert")
    _add_game_args(p, writes=True)
    p.set_defaults(func=cmd_pack_build)

    mu = sub.add_parser("music", help="convert the game's music for the Wii (needs ffmpeg)")
    mu_sub = mu.add_subparsers(dest="music_command", required=True)
    p = mu_sub.add_parser("build", help="convert every track to IMA ADPCM, in converted/data/music")
    p.add_argument(
        "--out",
        default="converted/data",
        help="the data folder to write music/ into (default converted/data; make sddata copies it)",
    )
    p.add_argument("--ffmpeg", metavar="PATH", help="the ffmpeg program (default: found on PATH)")
    _add_game_args(p, writes=True)
    p.set_defaults(func=cmd_music_build)

    p = pk_sub.add_parser("info", help="what built a pack, and its contents by kind")
    p.add_argument("file")
    p.set_defaults(func=cmd_pack_info)

    p = pk_sub.add_parser(
        "collision", help="what a cell's objects collide with (from the pack alone)"
    )
    p.add_argument("file")
    p.add_argument(
        "cell",
        help="an interior's name (or part of it), "
        'or "x,y" after -- (pack collision FILE -- -2,-9)',
    )
    p.set_defaults(func=cmd_pack_collision)

    p = pk_sub.add_parser("list", help="list the files in a pack")
    p.add_argument("file")
    p.add_argument("match", nargs="?", help="only names containing this")
    p.set_defaults(func=cmd_pack_list)

    npc = sub.add_parser("npcs", help="check the NPCs in a pack")
    npc_sub = npc.add_subparsers(dest="npcs_command", required=True)
    p = npc_sub.add_parser(
        "check",
        help="pose every dressed NPC look and flag pieces far from their bones; "
        "--sheets DIR draws them all to web pages",
    )
    p.add_argument("--pack", default="converted/data/guar.pak", help="the pack (pack build)")
    p.add_argument(
        "--sheets", metavar="DIR", help="also draw every look to DIR/index.html (a few minutes)"
    )
    p.add_argument(
        "--measure",
        action="store_true",
        help="instead: print each bone's farthest vertex (from a pack of the game alone)",
    )
    _add_game_args(p)
    p.set_defaults(func=cmd_npcs_check)

    p = sub.add_parser("budget", help="what each cell costs the Wii: memory, draw calls, triangles")
    p.add_argument(
        "--pack", default="converted/data/guar.pak", help="the pack (pack build) to measure"
    )
    p.add_argument(
        "--top", type=int, default=10, metavar="N", help="cells to list per table (default 10)"
    )
    p.add_argument(
        "--budget-mb", type=float, metavar="MB", help="flag cells needing more than this"
    )
    p.add_argument(
        "--cell",
        nargs="+",
        metavar="X Y | NAME",
        help="instead: the models that make up a place's triangles, the most first "
        '(an exterior\'s 3x3, "--cell -25 19", or an interior by name)',
    )
    p.add_argument(
        "--alpha",
        action="store_true",
        help="with --cell: also its models' see-through parts, how the Wii draws them, and "
        "their textures level by level",
    )
    _add_game_args(p)
    p.set_defaults(func=cmd_budget)

    prof = sub.add_parser("profile", help="choose which game files and mods a build uses")
    prof_sub = prof.add_subparsers(dest="profile_command", required=True)

    p = prof_sub.add_parser("list", help="list profiles")
    p.set_defaults(func=cmd_profile_list)

    p = prof_sub.add_parser("show", help="show the files a profile uses, found on this computer")
    p.add_argument("name", nargs="?", default="vanilla")
    p.add_argument("--data", metavar="DIR", help="Morrowind's Data Files folder")
    p.set_defaults(func=cmd_profile_show)

    p = prof_sub.add_parser("new", help="make a profile file to edit")
    p.add_argument("name")
    p.set_defaults(func=cmd_profile_new)

    tex = sub.add_parser("texture", help="convert textures to the Wii's formats")
    tex_sub = tex.add_subparsers(dest="texture_command", required=True)

    p = tex_sub.add_parser("convert", help="convert a DDS texture to a .gtx file")
    p.add_argument(
        "input",
        help="a .dds file, or with --data a path in the game data like textures\\tx_rock_01.dds",
    )
    p.add_argument("output", help="the .gtx file to write")
    _add_game_args(p)
    p.add_argument(
        "--max-size",
        type=int,
        default=512,
        metavar="N",
        help="largest width or height to keep, using smaller mipmaps (default 512)",
    )
    p.set_defaults(func=cmd_texture_convert)

    p = tex_sub.add_parser(
        "check", help="convert every texture in the game data in memory and report totals"
    )
    _add_game_args(p)
    p.add_argument("--max-size", type=int, default=512, metavar="N", help="as for convert")
    p.set_defaults(func=cmd_texture_check)

    p = tex_sub.add_parser("info", help="describe a .gtx file")
    p.add_argument("file")
    p.set_defaults(func=cmd_texture_info)

    p = tex_sub.add_parser("preview", help="decode a .gtx file to a PNG, as the Wii will show it")
    p.add_argument("input")
    p.add_argument("output", help="the .png file to write")
    p.add_argument("--level", type=int, default=0, help="mipmap level (default 0, the largest)")
    p.set_defaults(func=cmd_texture_preview)

    mesh = sub.add_parser("mesh", help="read models and animations (.nif, .kf)")
    mesh_sub = mesh.add_subparsers(dest="mesh_command", required=True)

    p = mesh_sub.add_parser(
        "check", help="read every model in the game data in memory and report totals"
    )
    _add_game_args(p)
    p.set_defaults(func=cmd_mesh_check)

    p = mesh_sub.add_parser(
        "convert", help="convert models and their textures for the Wii (.gmd and .gtx)"
    )
    p.add_argument(
        "models", nargs="+", help="models in the game data, like o\\contain_barrel_01.nif"
    )
    p.add_argument(
        "--out", required=True, help="output folder (copy it to guar/data on the SD card)"
    )
    _add_game_args(p, writes=True)
    p.add_argument("--max-size", type=int, default=512, metavar="N", help="as for texture convert")
    p.set_defaults(func=cmd_mesh_convert)

    p = mesh_sub.add_parser("preview", help="render a .gmd file to a PNG, from its Wii data")
    p.add_argument("input")
    p.add_argument("output", help="the .png file to write")
    p.add_argument("--root", help="folder the textures are in (default: the one above meshes/)")
    p.add_argument("--width", type=int, default=480)
    p.add_argument("--height", type=int, default=360)
    p.set_defaults(func=cmd_mesh_preview)

    p = mesh_sub.add_parser("info", help="show a model's scene graph, shapes, and textures")
    p.add_argument(
        "input",
        help="a .nif file, or with --data a path in the game data like o\\contain_barrel_01.nif",
    )
    _add_game_args(p)
    p.set_defaults(func=cmd_mesh_info)

    return parser


def main(argv: list[str] | None = None) -> int:
    if argv is None:
        argv = sys.argv[1:]
    guided = not argv  # what a player gets: install, asking the way
    args = build_parser().parse_args(argv or ["install"])
    try:
        result = _run(args)
    finally:
        if guided and getattr(sys, "frozen", False) and sys.stdin.isatty():
            input("\nPress Enter to close.")  # a window opened by double-clicking
    return result


def _run(args: argparse.Namespace) -> int:
    try:
        return args.func(args)
    except BrokenPipeError:
        # The output was cut short on purpose, e.g. by '| head'. Point stdout
        # at nothing so Python doesn't complain while exiting.
        os.dup2(os.open(os.devnull, os.O_WRONLY), sys.stdout.fileno())
        return 0
    except (
        BsaError,
        dialogue.DialogueError,
        items.ItemsError,
        EsmError,
        InstallError,
        LoadOrderError,
        MeshError,
        NifError,
        PackError,
        ProfileError,
        TextureError,
        OSError,
    ) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    multiprocessing.freeze_support()  # pack build's workers, in a bundled program
    sys.exit(main())

#!/usr/bin/env python3
"""guarconv - offline converter from Morrowind data to Guar's Wii formats.

Right now it inspects BSA archives and content files, merges a load order
of masters and plugins, converts textures, and reads models. Other stages
(meshes to display lists, audio to DSP ADPCM, cell packing) get added here
as subcommands as the engine grows.

Examples:
    python tools/converter/guarconv.py bsa list  gamedata/Morrowind.bsa --ext .nif
    python tools/converter/guarconv.py bsa stats gamedata/Morrowind.bsa
    python tools/converter/guarconv.py bsa extract gamedata/Morrowind.bsa \\
        "meshes\\f\\flora_tree_ai_01.nif" out.nif
    python tools/converter/guarconv.py esm info gamedata/MyMod.esp
    python tools/converter/guarconv.py plugins merge --data gamedata \\
        Morrowind.esm Tribunal.esm Bloodmoon.esm MyMod.esp
    python tools/converter/guarconv.py plugins merge --openmw-cfg ~/.config/openmw/openmw.cfg
    python tools/converter/guarconv.py data which --openmw-cfg openmw.cfg \\
        "textures\\tx_rock_01.dds"
    python tools/converter/guarconv.py mesh check --data gamedata
    python tools/converter/guarconv.py mesh info --data gamedata "o\\contain_barrel_01.nif"
"""

from __future__ import annotations

import argparse
import concurrent.futures
import io
import os
import re
import sys
import time
from collections import defaultdict
from pathlib import Path, PureWindowsPath

sys.path.insert(0, str(Path(__file__).resolve().parent))

from bsa import BsaArchive, BsaError  # noqa: E402
from esm import (  # noqa: E402
    ContentFile,
    EsmError,
    iter_records,
    record_key,
    write_content_file,
    write_record,
)
from loadorder import LoadOrderError, flatten, merge  # noqa: E402
from nif import (  # noqa: E402
    GEOMETRY_DATA_TYPES,
    NifError,
    describe_tree,
    read_nif,
    texture_names,
    triangle_count,
)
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


def _unquote_cfg(value: str) -> str:
    """openmw.cfg paths may be quoted, with & as the escape character."""
    value = value.strip()
    if len(value) >= 2 and value[0] == '"':
        out, i = [], 1
        while i < len(value) and value[i] != '"':
            if value[i] == "&" and i + 1 < len(value):
                i += 1
            out.append(value[i])
            i += 1
        return "".join(out)
    return value


def parse_openmw_cfg(path: Path) -> tuple[list[Path], list[str], list[str]]:
    """Returns (data directories, content files, archives), each in order."""
    data_dirs: list[Path] = []
    content: list[str] = []
    archives: list[str] = []
    local: Path | None = None
    for raw in path.read_text(encoding="utf-8", errors="replace").splitlines():
        line = raw.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, value = (part.strip() for part in line.split("=", 1))
        if key == "data":
            data_dirs.append(Path(_unquote_cfg(value)).expanduser())
        elif key == "data-local":
            local = Path(_unquote_cfg(value)).expanduser()
        elif key == "content":
            content.append(value)
        elif key == "fallback-archive":
            archives.append(value)
    if local is not None:
        data_dirs.append(local)  # data-local always comes last
    return data_dirs, content, archives


def find_in_dirs(name: str, dirs: list[Path]) -> Path | None:
    """Finds a file by case-insensitive name; later directories win."""
    candidate = Path(name)
    if candidate.is_file():
        return candidate
    lowered = name.lower()
    for d in reversed(dirs):
        if not d.is_dir():
            continue
        for entry in d.iterdir():
            if entry.name.lower() == lowered and entry.is_file():
                return entry
    return None


def _load_order_inputs(args: argparse.Namespace) -> tuple[list[Path], list[str], list[str]]:
    data_dirs = [Path(d) for d in (args.data or [])]
    content = list(getattr(args, "files", None) or [])
    archives = list(getattr(args, "archive", None) or [])
    if args.openmw_cfg:
        cfg_dirs, cfg_content, cfg_archives = parse_openmw_cfg(Path(args.openmw_cfg).expanduser())
        data_dirs = cfg_dirs + data_dirs
        content = content or cfg_content
        archives = cfg_archives + archives
    return data_dirs, content, archives


def cmd_plugins_merge(args: argparse.Namespace) -> int:
    data_dirs, content, _archives = _load_order_inputs(args)
    if not content:
        print("error: no content files given (list them, or use --openmw-cfg)", file=sys.stderr)
        return 1

    files = []
    for name in content:
        path = find_in_dirs(name, data_dirs)
        if path is None:
            print(f"error: can't find {name}", file=sys.stderr)
            return 1
        files.append(ContentFile.load(path))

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


# The base game's archives load first, in this order; other archives follow.
BASE_ARCHIVES = ["morrowind.bsa", "tribunal.bsa", "bloodmoon.bsa"]


def default_archives(data_dirs: list[Path]) -> list[str]:
    """Every .bsa in the data directories, base game archives first."""
    found = {}
    for d in data_dirs:
        if d.is_dir():
            for entry in d.iterdir():
                if entry.suffix.lower() == ".bsa":
                    found.setdefault(entry.name.lower(), entry.name)
    base = [found[n] for n in BASE_ARCHIVES if n in found]
    others = sorted(name for key, name in found.items() if key not in BASE_ARCHIVES)
    return base + others


def build_vfs(args: argparse.Namespace) -> Vfs:
    """The game's files as the engine would see them: loose files over archives."""
    data_dirs, _content, archives = _load_order_inputs(args)
    if not archives:
        archives = default_archives(data_dirs)
    vfs = Vfs()
    for name in archives:
        path = find_in_dirs(name, data_dirs)
        if path is None:
            raise OSError(f"can't find archive {name}")
        vfs.add_archive(path)
    for d in data_dirs:
        if d.is_dir():
            vfs.add_dir(d)
    return vfs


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


# ---- textures ------------------------------------------------------------------


def read_game_file(
    name: str, args: argparse.Namespace, folder: str = "textures"
) -> tuple[str, bytes]:
    """Reads a file from disk, or from the game data (loose files and BSAs)
    when --data or --openmw-cfg is given, also trying it inside folder.
    Returns (display name, bytes)."""
    path = Path(name)
    if path.is_file():
        return path.name, path.read_bytes()
    if not (args.data or args.openmw_cfg):
        raise OSError(f"{name}: no such file (use --data to read from the game's data)")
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


def _worker_init(args: argparse.Namespace) -> None:
    global _worker_vfs
    _worker_vfs = build_vfs(args)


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
    vfs = build_vfs(args)
    names = [n for n in vfs.names() if n.endswith(".dds")]
    other = [n for n in vfs.names() if n.startswith("textures\\") and not n.endswith(".dds")]
    if not names:
        print("error: no .dds files found (check --data)", file=sys.stderr)
        return 1

    start = time.time()
    results = []
    jobs = [(name, args.max_size) for name in names]
    with concurrent.futures.ProcessPoolExecutor(initializer=_worker_init, initargs=(args,)) as pool:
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
    return {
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


def _error_kind(message: str) -> str:
    """Groups errors that differ only in numbers (offsets, indices)."""
    return re.sub(r"\d+", "N", message)


def texture_candidates(name: str) -> list[str]:
    """Where the game looks for a texture a model names: inside textures\\
    (added if missing), and with the extension swapped for .dds, since
    Morrowind's DDS files replaced the original TGA and BMP ones."""
    path = name.replace("/", "\\").lower().lstrip("\\")
    if not path.startswith("textures\\"):
        path = "textures\\" + path
    stem, dot, _ext = path.rpartition(".")
    return [path, stem + ".dds"] if dot else [path, path + ".dds"]


def cmd_mesh_check(args: argparse.Namespace) -> int:
    """Reads every model and animation in the game data in memory and reports
    totals, so the NIF reader is tested against real files."""
    vfs = build_vfs(args)
    names = [n for n in vfs.names() if n.endswith((".nif", ".kf"))]
    if not names:
        print("error: no .nif or .kf files found (check --data)", file=sys.stderr)
        return 1

    start = time.time()
    results = []
    with concurrent.futures.ProcessPoolExecutor(initializer=_worker_init, initargs=(args,)) as pool:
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
    return 0


def _add_load_order_args(p: argparse.ArgumentParser) -> None:
    p.add_argument(
        "--data",
        action="append",
        metavar="DIR",
        help="data directory to search (repeatable; later wins)",
    )
    p.add_argument(
        "--openmw-cfg",
        metavar="FILE",
        help="take data directories, content files, and archives from an openmw.cfg",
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
    _add_load_order_args(p)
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

    data = sub.add_parser("data", help="look up game data across data directories and archives")
    data_sub = data.add_subparsers(dest="data_command", required=True)

    p = data_sub.add_parser("which", help="show which directory or archive provides a file")
    p.add_argument("names", nargs="+", help="paths like textures\\tx_rock_01.dds")
    _add_load_order_args(p)
    p.add_argument(
        "--archive",
        action="append",
        metavar="BSA",
        help="BSA to include (repeatable; later wins; loose files still win)",
    )
    p.set_defaults(func=cmd_data_which)

    tex = sub.add_parser("texture", help="convert textures to the Wii's formats")
    tex_sub = tex.add_subparsers(dest="texture_command", required=True)

    p = tex_sub.add_parser("convert", help="convert a DDS texture to a .gtx file")
    p.add_argument(
        "input",
        help="a .dds file, or with --data a path in the game data like textures\\tx_rock_01.dds",
    )
    p.add_argument("output", help="the .gtx file to write")
    _add_load_order_args(p)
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
    _add_load_order_args(p)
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
    _add_load_order_args(p)
    p.set_defaults(func=cmd_mesh_check)

    p = mesh_sub.add_parser("info", help="show a model's scene graph, shapes, and textures")
    p.add_argument(
        "input",
        help="a .nif file, or with --data a path in the game data like o\\contain_barrel_01.nif",
    )
    _add_load_order_args(p)
    p.set_defaults(func=cmd_mesh_info)

    return parser


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    try:
        return args.func(args)
    except BrokenPipeError:
        # The output was cut short on purpose, e.g. by '| head'. Point stdout
        # at nothing so Python doesn't complain while exiting.
        os.dup2(os.open(os.devnull, os.O_WRONLY), sys.stdout.fileno())
        return 0
    except (BsaError, EsmError, LoadOrderError, NifError, TextureError, OSError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())

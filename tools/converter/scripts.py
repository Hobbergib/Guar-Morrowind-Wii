"""The game's scripts, compiled by OpenMW's script compiler (tools/scriptc).

The compiler is OpenMW's own C++ (third_party/openmw), built as a small
program, scriptc, that this module runs. It's given what OpenMW's
CompilerContext would ask the game (docs/formats.md, "Script compiler
input"): every script's text (SCPT's SCTX), every global's type (GLOB's
FNAM), and every record a script can name, with the script it carries
(SCRI): the record types MWScript::CompilerContext::isId searches.

guarconv scripts check reports what fails, and which of the game's
functions the scripts use that Guar doesn't have yet; pack build puts each
compiled script in the pack as scripts/<id>.gsc, the globals with their
starting values in pack/globals.txt, the start scripts in
pack/startscripts.txt, those they start in pack/startedscripts.txt, and the
functions' names in pack/functions.txt (docs/formats.md), for the Wii's
interpreter (script/scriptvm.c, a port of OpenMW's).
"""

from __future__ import annotations

import math
import os
import struct
import subprocess
import sys
import tempfile
from dataclasses import dataclass, field
from pathlib import Path

from esm import ENCODING
from pack import normalize

# MWScript::CompilerContext::isId's record types (and scripts themselves).
ID_TYPES = (
    "ACTI",
    "ALCH",
    "APPA",
    "ARMO",
    "BOOK",
    "CLOT",
    "CONT",
    "CREA",
    "DOOR",
    "INGR",
    "LEVC",
    "LEVI",
    "LIGH",
    "LOCK",
    "MISC",
    "NPC_",
    "PROB",
    "REPA",
    "STAT",
    "WEAP",
)

EXE = "scriptc.exe" if os.name == "nt" else "scriptc"
GLOBALS_NAME = "pack/globals.txt"
START_SCRIPTS_NAME = "pack/startscripts.txt"
STARTED_SCRIPTS_NAME = "pack/startedscripts.txt"
FUNCTIONS_NAME = "pack/functions.txt"
SCRIPT_IDS_NAME = "pack/scriptids.bin"
SCRIPT_IDS_MAGIC = b"GSID"
SCRIPT_ID_ENTRY = struct.Struct(">QI")  # the ID's hash, its script (offset | IS_SCRIPT)
NO_SCRIPT = 0x7FFFFFFF
IS_SCRIPT = 0x80000000
# The game functions Guar has: their opcodes (all in segment 5)
OPCODES_H = Path(__file__).resolve().parents[2] / "include" / "script" / "opcodes.h"
GSC_HEADER = 48


@dataclass
class ScriptResult:
    name: str
    ok: bool
    instructions: int = 0
    locals: tuple[int, int, int] = (0, 0, 0)  # shorts, longs, floats
    warnings: int = 0
    errors: int = 0
    messages: list[str] = field(default_factory=list)  # the compiler's lines about it


def find_scriptc() -> Path | None:
    """scriptc: $GUAR_SCRIPTC, inside or beside a bundled setup program (the
    release workflow puts it inside: PyInstaller unpacks it with the rest),
    or built in this checkout (make scriptc)."""
    env = os.environ.get("GUAR_SCRIPTC")
    candidates = [Path(env)] if env else []
    if getattr(sys, "frozen", False):
        if hasattr(sys, "_MEIPASS"):
            candidates.append(Path(sys._MEIPASS) / EXE)
        candidates.append(Path(sys.executable).parent / EXE)
    candidates.append(Path(__file__).resolve().parents[1] / "scriptc" / "build" / EXE)
    return next((c for c in candidates if c.is_file()), None)


def _field(text: str | None) -> str:
    """A field of the compiler's input: tab-separated, so IDs with spaces
    (which scripts name in quotes) survive; tabs and line breaks can't be
    in one."""
    text = text or ""
    return "" if any(c in text for c in "\t\r\n") else text


def scriptc_input(world) -> bytes:
    """The compiler's input for a merged load order."""
    out = bytearray(b"GUARSCRIPTS 1\n")

    def line(*fields: str) -> None:
        out.extend(("\t".join(fields) + "\n").encode(ENCODING, errors="replace"))

    for key, (rec, _file) in world.records.items():
        if rec.deleted:
            continue
        if key[0] == "GLOB":
            name = _field(rec.string("NAME"))
            fnam = rec.first("FNAM")
            kind = chr(fnam.data[0]) if fnam is not None and fnam.data else ""
            if name and kind in ("s", "l", "f"):  # as globals_list; OpenMW refuses others
                line("global", name, kind)
        elif key[0] in ID_TYPES:
            name = _field(rec.string("NAME"))
            if name:
                line("object", name, _field(rec.string("SCRI")) or "-")
    for key, (rec, _file) in world.records.items():
        if key[0] != "SCPT" or rec.deleted:
            continue
        name = _field(rec.string("SCHD"))
        if not name:
            continue
        text = rec.first("SCTX")
        body = text.data if text is not None else b""
        line("script", name, str(len(body)))
        out.extend(body)
    return bytes(out)


def parse_output(text: str) -> tuple[list[ScriptResult], list[str]]:
    """scriptc's report: a result per script, with the compiler's own lines
    that came before it, and any lines left over."""
    results: list[ScriptResult] = []
    pending: list[str] = []
    for line in text.splitlines():
        words = line.split("\t")
        if len(words) == 7 and words[0] == "ok":
            n = [int(w) for w in words[2:]]
            results.append(ScriptResult(words[1], True, n[0], (n[1], n[2], n[3]), n[4], 0, pending))
            pending = []
        elif len(words) == 3 and words[0] == "failed":
            results.append(ScriptResult(words[1], False, errors=int(words[2]), messages=pending))
            pending = []
        elif words[0] == "total":
            continue
        else:
            pending.append(line)
    return results, pending


def compile_all(
    world, scriptc: Path, only: list[str] | None = None, compiled: dict | None = None
) -> tuple[list[ScriptResult], list[str]]:
    """Compiles the load order's scripts (or only those named). With
    compiled, fills it with each compiled script's .gsc by its name."""
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "scripts.txt"
        path.write_bytes(scriptc_input(world))
        out = Path(tmp) / "scripts.gscb"
        extra = ["--out", str(out)] if compiled is not None else []
        run = subprocess.run(
            [str(scriptc), str(path), *extra, *(only or [])],
            capture_output=True,
            check=False,
        )
        if run.returncode == 0 and compiled is not None:
            if not out.is_file():  # an older scriptc, without --out
                raise RuntimeError(f"{scriptc} wrote no compiled scripts: rebuild it")
            compiled.update(read_bundle(out.read_bytes()))
    if run.returncode != 0:
        raise RuntimeError(run.stderr.decode(errors="replace").strip() or "scriptc failed")
    return parse_output(run.stdout.decode(ENCODING, errors="replace"))


def compile_results(
    world, scriptc: Path, results: list[tuple[str, bytes]]
) -> tuple[list[bytes | None], list[str]]:
    """What dialogue responses do (INFO's BNAM), as OpenMW's DialogueManager::
    compile does: each a speaker's script ("" for none), whose variables it
    can use, and its text. Returns each one's .gsc, None for those that don't
    compile (OpenMW ignores them), and the compiler's lines about those."""
    if not results:
        return [], []
    with tempfile.TemporaryDirectory() as tmp:
        path, out = Path(tmp) / "scripts.txt", Path(tmp) / "results.gscb"
        with open(path, "wb") as f:
            f.write(scriptc_input(world))
            for i, (script, text) in enumerate(results):
                f.write(f"result\t{i}\t{script or '-'}\t{len(text)}\n".encode(ENCODING, "replace"))
                f.write(text)
        run = subprocess.run(
            [str(scriptc), str(path), "--results", "--out", str(out)],
            capture_output=True,
            check=False,
        )
        if run.returncode != 0 or not out.is_file():
            why = run.stderr.decode(errors="replace").strip()
            raise RuntimeError(why or f"{scriptc} compiled no results: rebuild it")
        compiled = read_bundle(out.read_bytes())
    said, _ = parse_output(run.stdout.decode(ENCODING, errors="replace"))
    messages = [line for r in said if not r.ok for line in r.messages]
    return [compiled.get(str(i)) for i in range(len(results))], messages


def read_bundle(data: bytes) -> dict[str, bytes]:
    """scriptc --out's file: name -> .gsc."""
    if data[:4] != b"GSCB":
        raise RuntimeError("scriptc wrote no scripts")
    (count,) = struct.unpack_from(">I", data, 4)
    at, found = 8, {}
    for _ in range(count):
        (name_len,) = struct.unpack_from(">H", data, at)
        # latin-1: each byte one character, so the pack's name has the
        # script's own bytes, as the Wii looks it up
        name = data[at + 2 : at + 2 + name_len].decode("latin-1")
        at += 2 + name_len
        (size,) = struct.unpack_from(">I", data, at)
        found[name] = data[at + 4 : at + 4 + size]
        at += 4 + size
    return found


def pack_name(script: str) -> str:
    """The pack's name for a script: its ASCII letters lowercased, as the
    Wii lowercases them (script/scriptstore.c, core/pack.c)."""
    return f"scripts/{normalize(script)}.gsc"


def float_cast(value: float, bits: int) -> int:
    """OpenMW's floatCast (components/esm3/variantimp.cpp), for a global's
    FLTV as an integer: through int32 (outside its range, or NaN, its
    lowest), then cut to the type's size."""
    if math.isnan(value) or value < -(2**31) or value > 2**31 - 1:
        v = -(2**31)
    else:
        v = int(value)  # toward zero, as a C++ cast
    if bits == 16:
        v = (v + 2**15) % 2**16 - 2**15
    return v


def globals_list(world) -> bytes:
    """pack/globals.txt: a line a global, tab-separated: its name, its type
    (s, l, f) and starting value, as OpenMW reads them (ESM::Variant)."""
    lines = []
    for key, (rec, _file) in world.records.items():
        if key[0] != "GLOB" or rec.deleted:
            continue
        name = _field(rec.string("NAME"))
        fnam = rec.first("FNAM")
        kind = chr(fnam.data[0]) if fnam is not None and fnam.data else ""
        if not name or kind not in ("s", "l", "f"):
            continue
        fltv = rec.first("FLTV")
        value = 0.0
        if fltv is not None and len(fltv.data) >= 4:
            value = struct.unpack_from("<f", fltv.data)[0]
        if kind == "f":
            text = f"{value:.9g}"
        else:
            text = str(float_cast(value, 16 if kind == "s" else 32))
        lines.append(f"{name}\t{kind}\t{text}\n")
    return "".join(lines).encode(ENCODING, errors="replace")


def start_scripts(world) -> bytes:
    """pack/startscripts.txt: the global scripts a new game starts, a line
    each, as OpenMW's GlobalScripts::addStartup: "main", then every start
    script (SSCR, whose NAME is the script's ID). OpenMW runs global
    scripts in order of their IDs, so the order here doesn't matter."""
    names = ["main"]
    for key, (rec, _file) in world.records.items():
        if key[0] == "SSCR" and not rec.deleted:
            name = _field(rec.string("NAME"))
            if name and name.lower() not in (n.lower() for n in names):
                names.append(name)
    return "".join(n + "\n" for n in names).encode(ENCODING, errors="replace")


def gsc_strings(gsc: bytes) -> list[str]:
    """A compiled script's string literals (docs/formats.md)."""
    codes, ints, floats, strings, size = struct.unpack_from(">5I", gsc, 8)
    at = GSC_HEADER + 4 * (codes + ints + floats)
    offsets = struct.unpack_from(f">{strings}I", gsc, at)
    blob = gsc[at + 4 * strings : at + 4 * strings + size]
    return [blob[o : blob.index(b"\0", o)].decode("latin-1") for o in offsets]


def started_scripts(starts: bytes, compiled: dict[str, bytes]) -> bytes:
    """pack/startedscripts.txt: the compiled scripts the start scripts
    name, and those they name in turn, a line each: what StartScript brings
    in on a game's first frame. The Wii reads them at start-up with the
    start scripts, as reading them from the SD card one by one in that
    frame made it 50 ms long. Naming one is enough to be listed: reading one
    script too many costs nothing in play."""
    by_name = {normalize(name): name for name in compiled}
    todo = [normalize(n) for n in starts.decode("latin-1").splitlines()]
    seen, found = set(todo), []
    while todo:
        gsc = compiled.get(by_name.get(todo.pop(0), ""))
        for text in gsc_strings(gsc) if gsc else ():
            key = normalize(text)
            if key in by_name and key not in seen:
                seen.add(key)
                todo.append(key)
                found.append(by_name[key])
    return "".join(n + "\n" for n in found).encode("latin-1")


@dataclass
class Function:
    """A game function the compiler knows (an extension): its keyword and
    opcodes."""

    name: str  # the keyword, lowercase
    kind: str  # "function" (gives a value) or "instruction"
    segment: int  # 3 or 5
    opcode: int
    explicit: int | None  # with an explicit reference ("x"->Enable), if it has one
    takes: int | None = None  # values, besides that reference and optional ones


def functions(scriptc: Path) -> list[Function]:
    """scriptc --functions: every game function OpenMW's compiler knows."""
    run = subprocess.run([str(scriptc), "--functions"], capture_output=True, check=False)
    if run.returncode != 0 or not run.stdout.startswith((b"function", b"instruction")):
        raise RuntimeError(f"{scriptc} doesn't list functions (--functions): rebuild it")
    table = []
    for line in run.stdout.decode().splitlines():
        kind, name, segment, opcode, explicit, *takes = line.split("\t")
        table.append(
            Function(
                name,
                kind,
                int(segment),
                int(opcode, 16),
                None if explicit == "-" else int(explicit, 16),
                int(takes[0]) if takes else None,
            )
        )
    return table


def functions_list(table: list[Function]) -> bytes:
    """pack/functions.txt: a line per opcode, segment, opcode (hexadecimal)
    and the function's name, so the Wii can name one it doesn't have; and for
    an instruction how many values it takes, so it can go on past one."""
    lines: dict[tuple[int, int], str] = {}
    for f in table:
        for opcode, reference in ((f.opcode, 0), (f.explicit, 1)):
            if opcode is None:
                continue
            takes = f.kind == "instruction" and f.takes is not None
            lines[(f.segment, opcode)] = f.name + (f"\t{f.takes + reference}" if takes else "")
    return "".join(
        f"{seg}\t{op:#x}\t{rest}\n" for (seg, op), rest in sorted(lines.items())
    ).encode()


def opcodes_used(gsc: bytes) -> set[tuple[int, int]]:
    """The game functions' (segment, opcode) a compiled script calls."""
    (count,) = struct.unpack_from(">I", gsc, 8)
    used = set()
    for (word,) in struct.iter_unpack(">I", gsc[GSC_HEADER : GSC_HEADER + 4 * count]):
        if word >> 26 == 0x32:
            used.add((5, word & 0x3FFFFFF))
        elif word >> 26 == 0x30:
            used.add((3, (word >> 8) & 0x3FFFF))
    return used


def function_usage(compiled: dict[str, bytes], table: list[Function]) -> dict[str, set[str]]:
    """Each game function the scripts call -> the scripts that call it."""
    by_opcode = {}
    for f in table:
        by_opcode[(f.segment, f.opcode)] = f.name
        if f.explicit is not None:
            by_opcode[(f.segment, f.explicit)] = f.name
    usage: dict[str, set[str]] = {}
    for script, gsc in compiled.items():
        for key in opcodes_used(gsc):
            if key in by_opcode:
                usage.setdefault(by_opcode[key], set()).add(script)
    return usage


def guar_functions(table: list[Function], header: Path = OPCODES_H) -> set[str] | None:
    """The functions Guar has (include/script/opcodes.h), or None without
    the engine's source (a bundled setup program)."""
    if not header.is_file():
        return None
    import re

    opcodes = {  # OP_: segment 5, OP3_: segment 3
        (int(segment or 5), int(value, 16))
        for segment, value in re.findall(
            r"#define OP(3?)_\w+\s+(0x[0-9a-fA-F]+)", header.read_text()
        )
    }
    return {f.name for f in table if {(f.segment, f.opcode), (f.segment, f.explicit)} & opcodes}


def coverage(compiled: dict[str, bytes], table: list[Function], have: set[str]) -> dict:
    """What Guar has of what the scripts call."""
    usage = function_usage(compiled, table)
    missing = {name: len(users) for name, users in usage.items() if name not in have}
    blocked = set().union(*(usage[name] for name in missing)) if missing else set()
    return {
        "used": len(usage),
        "have": len(usage) - len(missing),
        "missing": sorted(missing.items(), key=lambda kv: (-kv[1], kv[0])),
        "scripts": len(compiled),
        "complete": len(compiled) - len(blocked),  # scripts calling only functions Guar has
    }


def id_hash(name: str) -> int:
    """An ID's hash as the Wii's pack_hash makes it (core/pack.c): 64-bit
    FNV-1a over its bytes (Windows-1252), ASCII letters lowercased, "\\" as
    "/", leading slashes dropped."""
    data = name.encode(ENCODING, "replace").replace(b"\\", b"/").lstrip(b"/")
    h = 0xCBF29CE484222325
    for byte in data:
        if 65 <= byte <= 90:
            byte += 32
        h = ((h ^ byte) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def script_ids(world) -> bytes:
    """pack/scriptids.bin: what the Wii's console compiler asks the game, as
    OpenMW's CompilerContext: every ID a script can name (isId: the records
    of ID_TYPES and the scripts), each with its script, for other scripts'
    variables (getMemberType: a script by its own name first, else the
    object's). "GSID", u16 version 1, u16 0, u32 count, u32 names' size;
    then per ID, sorted by hash, its hash (u64) and its script's name's
    offset in the names (u32; 0x7FFFFFFF: none; top bit: the ID is a
    script); then the names, NUL-terminated (docs/formats.md)."""
    scripts: dict[int, str] = {}  # IDs that are scripts
    objects: dict[int, str] = {}  # the rest, with their scripts ("" for none)
    spelled: dict[int, str] = {}
    clashes: dict[int, str] = {}  # a hash two different IDs share: the second

    def spell(h: int, name: str) -> None:
        if spelled.setdefault(h, name).lower() != name.lower():
            clashes[h] = name

    for key, (rec, _file) in world.records.items():
        if rec.deleted:
            continue
        if key[0] == "SCPT":
            name = _field(rec.string("SCHD"))
            if name:
                h = id_hash(name)
                scripts[h] = name
                spell(h, name)
        elif key[0] in ID_TYPES:
            name = _field(rec.string("NAME"))
            if name:
                h = id_hash(name)
                objects[h] = _field(rec.string("SCRI"))
                spell(h, name)
    for h, other in clashes.items():
        # 64 bits: not expected, but the pack still builds without them
        print(
            f"warning: IDs {spelled[h]!r} and {other!r} have one hash: "
            "the console's scripts won't know either",
            file=sys.stderr,
        )
        scripts.pop(h, None)
        objects.pop(h, None)
    names = bytearray()
    at: dict[str, int] = {}

    def offset(script: str) -> int:
        if script not in at:
            at[script] = len(names)
            names.extend(script.encode(ENCODING, "replace") + b"\0")
        return at[script]

    entries = []
    for h in sorted(set(scripts) | set(objects)):
        if h in scripts:
            entries.append((h, offset(scripts[h]) | IS_SCRIPT))
        elif objects[h]:
            entries.append((h, offset(objects[h])))
        else:
            entries.append((h, NO_SCRIPT))
    head = SCRIPT_IDS_MAGIC + struct.pack(">HHII", 1, 0, len(entries), len(names))
    return head + b"".join(SCRIPT_ID_ENTRY.pack(*e) for e in entries) + bytes(names)

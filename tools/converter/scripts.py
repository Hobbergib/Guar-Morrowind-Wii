"""The game's scripts, compiled by OpenMW's script compiler (tools/scriptc).

The compiler is OpenMW's own C++ (third_party/openmw), built as a small
program, scriptc, that this module runs. It's given what OpenMW's
CompilerContext would ask the game (docs/formats.md, "Script compiler
input"): every script's text (SCPT's SCTX), every global's type (GLOB's
FNAM), and every record a script can name, with the script it carries
(SCRI): the record types MWScript::CompilerContext::isId searches.

guarconv scripts check reports what fails; pack build puts each compiled
script in the pack as scripts/<id>.gsc, and the globals with their starting
values in pack/globals.txt (docs/formats.md), for the Wii's interpreter
(script/scriptvm.c, a port of OpenMW's).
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
    """scriptc: $GUAR_SCRIPTC, beside a bundled setup program, or built in
    this checkout (make scriptc)."""
    env = os.environ.get("GUAR_SCRIPTC")
    candidates = [Path(env)] if env else []
    if getattr(sys, "frozen", False):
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

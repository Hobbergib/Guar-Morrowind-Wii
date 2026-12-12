"""The game's scripts, compiled by OpenMW's script compiler (tools/scriptc).

The compiler is OpenMW's own C++ (third_party/openmw), built as a small
program, scriptc, that this module runs. It's given what OpenMW's
CompilerContext would ask the game (docs/formats.md, "Script compiler
input"): every script's text (SCPT's SCTX), every global's type (GLOB's
FNAM), and every record a script can name, with the script it carries
(SCRI): the record types MWScript::CompilerContext::isId searches.

For now this checks that every script compiles (guarconv scripts check);
the Wii will run the compiled scripts in a later step of Phase 7.
"""

from __future__ import annotations

import os
import subprocess
import sys
import tempfile
from dataclasses import dataclass, field
from pathlib import Path

from esm import ENCODING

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
            kind = chr(fnam.data[0]) if fnam is not None and fnam.data else "f"
            if name and kind in "slf":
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
    world, scriptc: Path, only: list[str] | None = None
) -> tuple[list[ScriptResult], list[str]]:
    """Compiles the load order's scripts (or only those named)."""
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "scripts.txt"
        path.write_bytes(scriptc_input(world))
        run = subprocess.run(
            [str(scriptc), str(path), *(only or [])],
            capture_output=True,
            check=False,
        )
    if run.returncode != 0:
        raise RuntimeError(run.stderr.decode(errors="replace").strip() or "scriptc failed")
    return parse_output(run.stdout.decode(ENCODING, errors="replace"))

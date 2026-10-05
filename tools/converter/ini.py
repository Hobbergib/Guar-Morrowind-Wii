"""Morrowind.ini values the game needs, imported the way OpenMW does.

Weather, lighting, water, moons, font colors, and other constants live in
Morrowind.ini, not in the content files. OpenMW's importer
(apps/mwiniimporter) copies a fixed list of them into openmw.cfg as
"fallback" values, renaming "Section:Key" to "Section_Key" (spaces become
underscores too). The converter does the same and will store the result in
the pack, already parsed into numbers, so the Wii never reads an .ini.

* OpenMW's own defaults (from its openmw.cfg) come first, then every value
  Morrowind.ini has replaces them. A key that appears twice keeps the last
  value, as in OpenMW.
* Each key has a type (whole number, decimal number, or text) from
  OpenMW's components/fallback/validate.cpp; unused keys are dropped. Numbers are read like OpenMW
  does: from the start of the text, ignoring anything after; text that
  doesn't start with a number gives 0.
* Colors stay text ("117,141,164"); the engine splits them.

Morrowind.ini is in the game folder, next to Data Files. It's Windows-1252
text.
"""

from __future__ import annotations

import re
from pathlib import Path

from ini_keys import (
    DEFAULTS,
    FALLBACK_KEYS,
    FLOAT_KEYS,
    INT_KEYS,
    STRING_KEYS,
    STRING_PREFIXES,
)
from install import child_ci

_INT = re.compile(r"-?\d+")
_FLOAT = re.compile(r"-?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?")


def find_ini(data_files: Path) -> Path | None:
    """Morrowind.ini in the game folder above Data Files."""
    found = child_ci(data_files.parent, "Morrowind.ini")
    return found if found is not None and found.is_file() else None


def read_ini(text: str) -> dict[str, list[str]]:
    """'Section:Key' -> every value given, in order. Follows OpenMW's
    loadIniFile: ';' starts a comment, keys keep their spaces, and empty
    values are skipped."""
    values: dict[str, list[str]] = {}
    section = ""
    for line in text.splitlines():
        if not line:
            continue
        if line.startswith("["):
            end = line.find("]")
            if end >= 2:
                section = line[1:end]
            continue
        line = line.split(";", 1)[0]
        pos = line.find("=")
        if pos < 1:
            continue
        value = line[pos + 1 :]
        if value:
            values.setdefault(f"{section}:{line[:pos]}", []).append(value)
    return values


def fallback_name(key: str) -> str:
    """'Weather Clear:Sky Sunrise Color' -> 'Weather_Clear_Sky_Sunrise_Color'."""
    return key.replace(" ", "_").replace(":", "_")


def fallback_values(ini: dict[str, list[str]] | None) -> tuple[dict[str, str], int]:
    """OpenMW's defaults with Morrowind.ini's values on top. Returns the
    values by OpenMW name, and how many came from the .ini."""
    values = dict(DEFAULTS)
    from_ini = 0
    for key in FALLBACK_KEYS:
        found = (ini or {}).get(key)
        if found:
            values[fallback_name(key)] = found[-1]
            from_ini += 1
    return values, from_ini


def _number(pattern: re.Pattern, text: str, kind: type):
    match = pattern.match(text)
    if match is None:
        return kind(0)
    try:
        return kind(match.group(0))
    except ValueError:
        return kind(0)


def typed(values: dict[str, str]) -> dict[str, int | float | str]:
    """Values parsed by type, as OpenMW's Fallback::Map does. Unused keys
    are dropped; keys of unknown type are left out too."""
    out: dict[str, int | float | str] = {}
    for name, value in values.items():
        if name in INT_KEYS:
            out[name] = _number(_INT, value, int)
        elif name in FLOAT_KEYS:
            out[name] = _number(_FLOAT, value, float)
        elif name in STRING_KEYS or name.startswith(STRING_PREFIXES):
            out[name] = value
        # Anything else is unused (UNUSED_KEYS) or unknown, which OpenMW
        # ignores too.
    return out


def load(data_files: Path) -> tuple[dict[str, int | float | str], Path | None, int]:
    """The typed fallback values for an install, the .ini they came from
    (None if there isn't one), and how many values it supplied."""
    path = find_ini(data_files)
    ini = read_ini(path.read_text(encoding="cp1252", errors="replace")) if path else None
    values, from_ini = fallback_values(ini)
    return typed(values), path, from_ini

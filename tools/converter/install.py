"""Finds the Morrowind install: the "Data Files" folder holding Morrowind.esm.

Looks in the usual places on each system, in this order:

1. Steam: its default folders, the Flatpak and Snap versions on Linux, and
   every extra library folder listed in steamapps/libraryfolders.vdf (games
   installed on another drive).
2. The registry key the Steam and GOG installers both write on Windows
   (Bethesda Softworks\\Morrowind, "Installed Path"), the same one OpenMW's
   installation wizard reads.
3. GOG installs: C:\\GOG Games on Windows; Heroic, Lutris, and Wine
   folders on Linux.
4. OpenMW's openmw.cfg: only to find the folder with Morrowind.esm among
   its data= lines. Its load order is never used (see "Content policy" in
   docs/roadmap.md).

`--data` overrides all of this.
"""

from __future__ import annotations

import os
import re
import sys
from pathlib import Path


class InstallError(Exception):
    pass


def child_ci(folder: Path, name: str) -> Path | None:
    """folder/name, matching the name without regard to case (Linux file
    systems are case-sensitive; Morrowind's names aren't), spelled as it is
    on disk. macOS and Windows find a file by any case but keep the one it
    was made with, so the folder's listing is what tells."""
    try:
        entries = [entry.name for entry in folder.iterdir()]
    except OSError:
        return None
    if name in entries:
        return folder / name
    lowered = name.lower()
    for entry in entries:
        if entry.lower() == lowered:
            return folder / entry
    return None


def is_data_files(folder: Path) -> bool:
    return folder.is_dir() and child_ci(folder, "Morrowind.esm") is not None


def _data_files_in(game_dir: Path) -> Path | None:
    """The Data Files folder of a game folder, or the folder itself if it
    already is one."""
    if is_data_files(game_dir):
        return game_dir
    data = child_ci(game_dir, "Data Files") if game_dir.is_dir() else None
    return data if data is not None and is_data_files(data) else None


# ---- openmw.cfg ---------------------------------------------------------------


def unquote_cfg(value: str) -> str:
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
            data_dirs.append(Path(unquote_cfg(value)).expanduser())
        elif key == "data-local":
            local = Path(unquote_cfg(value)).expanduser()
        elif key == "content":
            content.append(value)
        elif key == "fallback-archive":
            archives.append(value)
    if local is not None:
        data_dirs.append(local)  # data-local always comes last
    return data_dirs, content, archives


# ---- where to look ----------------------------------------------------------------


def _steam_roots(home: Path) -> list[Path]:
    if sys.platform == "win32":
        roots = [
            Path(os.environ.get(var, default)) / "Steam"
            for var, default in (
                ("ProgramFiles(x86)", r"C:\Program Files (x86)"),
                ("ProgramFiles", r"C:\Program Files"),
            )
        ]
        steam = _registry_value(r"Software\Valve\Steam", "SteamPath", user=True)
        if steam:
            roots.insert(0, Path(steam))
        return roots
    if sys.platform == "darwin":
        return [home / "Library/Application Support/Steam"]
    return [
        home / ".local/share/Steam",
        home / ".steam/steam",
        home / ".steam/root",
        home / ".var/app/com.valvesoftware.Steam/.local/share/Steam",
        home / "snap/steam/common/.local/share/Steam",
    ]


def steam_libraries(root: Path) -> list[Path]:
    """A Steam folder and the extra libraries its libraryfolders.vdf lists."""
    libraries = [root]
    for vdf in (root / "steamapps/libraryfolders.vdf", root / "config/libraryfolders.vdf"):
        try:
            text = vdf.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        for match in re.finditer(r'"path"\s+"([^"]+)"', text):
            libraries.append(Path(match.group(1).replace("\\\\", "\\")))
    return libraries


def _registry_value(key: str, name: str, user: bool = False) -> str | None:
    if sys.platform != "win32":
        return None
    import winreg  # Windows only

    hive = winreg.HKEY_CURRENT_USER if user else winreg.HKEY_LOCAL_MACHINE
    for view in (winreg.KEY_WOW64_32KEY, winreg.KEY_WOW64_64KEY):
        try:
            with winreg.OpenKey(hive, key, 0, winreg.KEY_READ | view) as handle:
                return str(winreg.QueryValueEx(handle, name)[0])
        except OSError:
            continue
    return None


def _openmw_cfgs(home: Path) -> list[Path]:
    if sys.platform == "win32":
        return [home / "Documents/My Games/OpenMW/openmw.cfg"]
    if sys.platform == "darwin":
        return [home / "Library/Preferences/openmw/openmw.cfg"]
    config = Path(os.environ.get("XDG_CONFIG_HOME") or home / ".config")
    return [
        config / "openmw/openmw.cfg",
        home / ".var/app/org.openmw.OpenMW/config/openmw/openmw.cfg",
    ]


def candidates(home: Path | None = None) -> list[tuple[str, Path]]:
    """Every place an install might be, as (where it came from, folder)."""
    home = home or Path.home()
    out: list[tuple[str, Path]] = []
    seen_roots: set[str] = set()
    for root in _steam_roots(home):
        for library in steam_libraries(root):
            key = str(library.resolve()) if library.exists() else str(library)
            if key in seen_roots:
                continue
            seen_roots.add(key)
            out.append(("Steam", library / "steamapps/common/Morrowind"))

    installed = _registry_value(r"SOFTWARE\Bethesda Softworks\Morrowind", "Installed Path")
    if installed:
        out.append(("registry", Path(installed)))

    if sys.platform == "win32":
        out += [
            ("GOG", Path(r"C:\GOG Games\Morrowind")),
            ("GOG", Path(r"C:\GOG Games\Morrowind GOTY")),
        ]
    elif sys.platform != "darwin":
        patterns = [
            ("Heroic", home / "Games/Heroic", "*"),
            ("Lutris", home / "Games", "*/drive_c/GOG Games/*"),
            ("Wine", home / ".wine/drive_c", "GOG Games/*"),
            ("Wine", home / ".wine/drive_c", "Program Files (x86)/*/Morrowind"),
            ("GOG", home / "GOG Games", "*"),
        ]
        for label, base, pattern in patterns:
            if base.is_dir():
                out += [(label, p) for p in sorted(base.glob(pattern)) if "orrowind" in p.name]

    for cfg in _openmw_cfgs(home):
        if cfg.is_file():
            try:
                dirs, _content, _archives = parse_openmw_cfg(cfg)
            except OSError:
                continue
            out += [("openmw.cfg", d) for d in dirs]
    return out


def find_installs(home: Path | None = None) -> list[tuple[str, Path]]:
    """The Data Files folders that exist, each once, best first."""
    found: list[tuple[str, Path]] = []
    seen: set[str] = set()
    for label, folder in candidates(home):
        data = _data_files_in(folder)
        if data is None:
            continue
        key = str(data.resolve()).lower()
        if key not in seen:
            seen.add(key)
            found.append((label, data))
    return found


def data_files(explicit: str | Path | None, home: Path | None = None) -> tuple[Path, str]:
    """The Data Files folder to use, and how it was found. explicit comes
    from --data and wins; it may also be the game folder above Data Files."""
    if explicit is not None:
        folder = Path(explicit).expanduser()
        data = _data_files_in(folder)
        if data is None:
            raise InstallError(
                f"{folder}: no Morrowind.esm there (or in a Data Files folder in it)"
            )
        return data, "--data"
    found = find_installs(home)
    if not found:
        raise InstallError(
            "can't find Morrowind. Give its Data Files folder with --data, e.g. "
            '--data "$HOME/.local/share/Steam/steamapps/common/Morrowind/Data Files"'
        )
    label, data = found[0]
    return data, label

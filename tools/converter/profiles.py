"""Profiles: which game files go into a build (docs/roadmap.md, "Content
policy").

* The built-in "vanilla" profile is the official content only: Morrowind.esm,
  Tribunal.esm, and Bloodmoon.esm, whichever are installed, with their BSAs,
  from the base game's Data Files folder.
* A saved profile adds files on top, each named on its own line, in the
  style of OpenMW's openmw.cfg:

      data="/home/me/mods/Better Rocks"     a folder of loose files
      fallback-archive=BetterRocks.bsa      an archive
      content=BetterRocks.esp               a plugin or patch, in load order

  No wildcards and no whole-folder plugin lists: every extra file is named.
  Archives and plugins are found in Data Files or the profile's data
  folders (later folders win, as in OpenMW).

Profiles live in the user's settings folder (profiles_dir()), one
<name>.cfg file each, since they hold paths on that computer.
"""

from __future__ import annotations

import os
import sys
from dataclasses import dataclass, field
from pathlib import Path

from install import child_ci, unquote_cfg

OFFICIAL_CONTENT = ["Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"]
OFFICIAL_ARCHIVES = ["Morrowind.bsa", "Tribunal.bsa", "Bloodmoon.bsa"]
VANILLA = "vanilla"


class ProfileError(Exception):
    pass


@dataclass
class Profile:
    name: str
    path: Path | None = None  # None for the built-in vanilla profile
    data: list[Path] = field(default_factory=list)  # extra data folders
    archives: list[str] = field(default_factory=list)  # extra archives
    content: list[str] = field(default_factory=list)  # extra plugins, in load order

    @property
    def is_vanilla(self) -> bool:
        return not (self.data or self.archives or self.content)


def profiles_dir() -> Path:
    """Where saved profiles live: the user's settings folder for Guar."""
    home = Path.home()
    if sys.platform == "win32":
        base = Path(os.environ.get("APPDATA") or home / "AppData/Roaming")
    elif sys.platform == "darwin":
        base = home / "Library/Application Support"
    else:
        base = Path(os.environ.get("XDG_CONFIG_HOME") or home / ".config")
    return base / "guar" / "profiles"


def parse_profile(text: str, name: str, path: Path | None = None) -> Profile:
    profile = Profile(name, path)
    where = str(path) if path else name
    for number, raw in enumerate(text.splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        if "=" not in line:
            raise ProfileError(f"{where}:{number}: expected key=value, got {line!r}")
        key, value = (part.strip() for part in line.split("=", 1))
        value = unquote_cfg(value)
        if not value:
            raise ProfileError(f"{where}:{number}: {key} needs a value")
        if any(c in value for c in "*?"):
            raise ProfileError(f"{where}:{number}: no wildcards; name each file ({value})")
        if key == "data":
            profile.data.append(Path(value).expanduser())
        elif key == "fallback-archive":
            profile.archives.append(value)
        elif key == "content":
            profile.content.append(value)
        else:
            raise ProfileError(
                f"{where}:{number}: unknown setting {key!r} "
                "(a profile has data=, fallback-archive=, and content= lines)"
            )
    official = {n.lower() for n in OFFICIAL_CONTENT + OFFICIAL_ARCHIVES}
    for extra in profile.content + profile.archives:
        if extra.lower() in official:
            raise ProfileError(f"{where}: {extra} is official content, which is always included")
    return profile


def load_profile(name_or_path: str | None) -> Profile:
    """The vanilla profile, a saved profile by name, or a profile file."""
    if not name_or_path or name_or_path == VANILLA:
        return Profile(VANILLA)
    path = Path(name_or_path).expanduser()
    if not path.is_file():
        path = profiles_dir() / f"{name_or_path}.cfg"
    if not path.is_file():
        raise ProfileError(
            f"no profile {name_or_path!r} (looked for {path}); "
            f"make one with: guarconv profile new {name_or_path}"
        )
    name = path.stem if path.parent == profiles_dir() else str(path)
    return parse_profile(path.read_text(encoding="utf-8"), name, path)


def saved_profiles() -> list[str]:
    folder = profiles_dir()
    if not folder.is_dir():
        return []
    return sorted(p.stem for p in folder.glob("*.cfg"))


TEMPLATE = """\
# Guar profile "{name}".
#
# Official content is always included first: Morrowind.esm, Tribunal.esm,
# and Bloodmoon.esm (whichever you have) with their BSAs, from Data Files.
# Add extra files below, one per line, in load order. Every file is named;
# there are no wildcards. Plugins and archives are found in Data Files or in
# the data folders listed here (later folders win, as in OpenMW).
#
# Examples (remove the # to use one):
#
# data="/home/me/mods/Some Mod"
# fallback-archive=SomeMod.bsa
# content=SomeMod.esp
"""


def create_profile(name: str) -> Path:
    if name == VANILLA or not name or any(c in name for c in '/\\:*?"<>|'):
        raise ProfileError(f"{name!r} can't be a profile name")
    path = profiles_dir() / f"{name}.cfg"
    if path.exists():
        raise ProfileError(f"{path} already exists")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(TEMPLATE.format(name=name), encoding="utf-8")
    return path


# ---- resolving a profile against an install ----------------------------------------


@dataclass
class Resolved:
    """A profile's files found on disk: what a build reads."""

    profile: Profile
    base: Path  # the game's Data Files folder
    data_dirs: list[Path]  # base first, then the profile's folders; later wins
    archives: list[Path]  # official archives first, then the profile's
    content: list[Path]  # official content first, then the profile's, in load order

    def summary(self) -> list[str]:
        official = [p.name for p in self.content if p.name.lower() in _OFFICIAL_LOWER]
        lines = [f"Profile {self.profile.name}: official content ({', '.join(official)})"]
        extras = len(self.profile.data) + len(self.profile.archives) + len(self.profile.content)
        if extras:
            lines[0] += f" + {extras} extra file{'s' * (extras != 1)}:"
            lines += [f"  data folder  {d}" for d in self.profile.data]
            lines += [f"  archive      {a}" for a in self.profile.archives]
            lines += [f"  plugin       {c}" for c in self.profile.content]
        return lines


_OFFICIAL_LOWER = {n.lower() for n in OFFICIAL_CONTENT}


def find_file(name: str, dirs: list[Path]) -> Path | None:
    """A file by case-insensitive name; later folders win."""
    for folder in reversed(dirs):
        found = child_ci(folder, name)
        if found is not None and found.is_file():
            return found
    return None


def resolve(profile: Profile, base: Path) -> Resolved:
    for folder in profile.data:
        if not folder.is_dir():
            raise ProfileError(f"profile {profile.name}: data folder {folder} doesn't exist")
    data_dirs = [base] + profile.data

    content = [f for f in (child_ci(base, n) for n in OFFICIAL_CONTENT) if f is not None]
    if not content or content[0].name.lower() != "morrowind.esm":
        raise ProfileError(f"{base}: no Morrowind.esm")
    archives = [f for f in (child_ci(base, n) for n in OFFICIAL_ARCHIVES) if f is not None]

    missing = []
    for names, found_list in ((profile.archives, archives), (profile.content, content)):
        for name in names:
            found = find_file(name, data_dirs)
            if found is None:
                missing.append(name)
            else:
                found_list.append(found)
    if missing:
        raise ProfileError(
            f"profile {profile.name}: can't find {', '.join(missing)} in Data Files"
            + (" or the profile's data folders" if profile.data else "")
        )
    return Resolved(profile, base, data_dirs, archives, content)

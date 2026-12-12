"""What guarconv install puts on an SD card or USB drive, so the Wii can
run Guar from it with nothing else to do:

    apps/guar/boot.dol, meta.xml, icon.png   the Homebrew Channel's app
    guar/data/guar.pak                        the converted game
    guar/data/music/                          the music (with ffmpeg)

Guar's own files come from beside this program in a release (its apps/guar
folder), or, in a checkout of the repository, from the build (guar.dol)
and hbc/.
"""

from __future__ import annotations

import os
import shutil
import sys
from pathlib import Path

APP_FOLDER = Path("apps") / "guar"
DATA_FOLDER = Path("guar") / "data"
PACK = DATA_FOLDER / "guar.pak"
# The pack (about 300 MB) and the music (about 120 MB), with room to spare.
MIN_FREE = 700 * 1000 * 1000

REPO = Path(__file__).resolve().parents[2]


def _app_in(folder: Path) -> dict[str, Path] | None:
    dol, meta, icon = folder / "boot.dol", folder / "meta.xml", folder / "icon.png"
    if not (dol.is_file() and meta.is_file()):
        return None
    files = {"boot.dol": dol, "meta.xml": meta}
    if icon.is_file():
        files["icon.png"] = icon
    return files


def app_files(program_dir: Path | None = None, repo: Path | None = None) -> dict[str, Path] | None:
    """The app's files by the name they get in apps/guar (boot.dol, meta.xml,
    and icon.png if there is one), or None if there's no Guar build."""
    if program_dir is None and getattr(sys, "frozen", False):
        program_dir = Path(sys.executable).resolve().parent
    if program_dir is not None:
        found = _app_in(program_dir / APP_FOLDER)
        if found:
            return found
    repo = repo or REPO
    dol, meta, icon = repo / "guar.dol", repo / "hbc" / "meta.xml", repo / "hbc" / "icon.png"
    if not (dol.is_file() and meta.is_file()):
        return None
    files = {"boot.dol": dol, "meta.xml": meta}
    if icon.is_file():
        files["icon.png"] = icon
    return files


def copy_app(files: dict[str, Path], drive: Path) -> Path:
    """Puts the app's files in the drive's apps/guar; returns that folder."""
    target = drive / APP_FOLDER
    target.mkdir(parents=True, exist_ok=True)
    for name, source in files.items():
        shutil.copyfile(source, target / name)
    return target


def sync() -> None:
    """Writes what's still cached out to the drives (where the system can)."""
    if hasattr(os, "sync"):
        os.sync()

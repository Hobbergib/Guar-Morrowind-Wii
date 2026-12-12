"""The SD cards and USB drives plugged into this computer, for guarconv
install to write Guar onto.

The Wii reads FAT32 (the Homebrew Channel only finds apps on FAT), so each
drive says whether it's ready as it is. Found by what each system does
with removable drives:

* Linux: mounts under /run/media/<user>/ (udisks, as file managers mount
  them), /media/<user>/ or /media/ (older desktops), from /proc/mounts.
* macOS: the volumes under /Volumes/, apart from the startup disk.
* Windows: drive letters Windows calls removable (GetDriveTypeW).
"""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

FAT = {"vfat", "msdos", "fat", "fat32", "fat16"}  # names systems give FAT
REMOVABLE_ROOTS = ("/run/media/", "/media/")


@dataclass
class Drive:
    path: Path
    label: str
    filesystem: str  # lowercase, as the system names it ("" if unknown)
    free: int  # bytes
    size: int

    @property
    def fat(self) -> bool:
        return self.filesystem in FAT

    def describe(self) -> str:
        fs = self.filesystem.upper() if self.filesystem else "unknown format"
        note = "" if self.fat or not self.filesystem else " (not FAT32: the Wii can't read it)"
        return f"{self.label} at {self.path}: {fs}, {_gb(self.free)} free of {_gb(self.size)}{note}"


def _gb(n: int) -> str:
    return f"{n / 1e9:.1f} GB"


def _unescape_mount(text: str) -> str:
    """/proc/mounts writes spaces and the like as octal escapes (\\040)."""
    out, i = [], 0
    while i < len(text):
        if text[i] == "\\" and i + 3 < len(text) and text[i + 1 : i + 4].isdigit():
            out.append(chr(int(text[i + 1 : i + 4], 8)))
            i += 4
        else:
            out.append(text[i])
            i += 1
    return "".join(out)


def parse_mounts(text: str) -> list[tuple[Path, str]]:
    """(mount point, filesystem) for each removable-looking mount in a
    /proc/mounts listing."""
    found = []
    for line in text.splitlines():
        parts = line.split()
        if len(parts) < 3:
            continue
        point, fs = _unescape_mount(parts[1]), parts[2].lower()
        if point.startswith(REMOVABLE_ROOTS):
            found.append((Path(point), fs))
    return found


def _usage(path: Path) -> tuple[int, int]:
    try:
        u = shutil.disk_usage(path)
    except OSError:
        return 0, 0
    return u.free, u.total


def _linux() -> list[Drive]:
    try:
        text = Path("/proc/mounts").read_text(encoding="utf-8", errors="replace")
    except OSError:
        return []
    out = []
    for point, fs in parse_mounts(text):
        free, size = _usage(point)
        out.append(Drive(point, point.name, fs, free, size))
    return out


def parse_macos_mount(text: str) -> dict[str, str]:
    """Mount point -> filesystem from macOS's `mount` output, whose lines
    read "/dev/disk4s1 on /Volumes/WII (msdos, local, nodev, ...)"."""
    out = {}
    for line in text.splitlines():
        on, sep, rest = line.partition(" on ")
        point, paren, options = rest.rpartition(" (")
        if sep and paren:
            out[point] = options.split(",", 1)[0].strip(" )").lower()
    return out


def _macos() -> list[Drive]:
    out = []
    volumes = Path("/Volumes")
    if not volumes.is_dir():
        return out
    try:
        listing = subprocess.run(["mount"], capture_output=True, text=True, check=False).stdout
    except OSError:
        listing = ""
    filesystems = parse_macos_mount(listing)
    root = os.stat("/").st_dev
    for v in sorted(volumes.iterdir()):
        try:
            if not v.is_dir() or os.stat(v).st_dev == root:
                continue  # the startup disk is linked here too
        except OSError:
            continue
        free, size = _usage(v)
        out.append(Drive(v, v.name, filesystems.get(str(v), ""), free, size))
    return out


def _windows() -> list[Drive]:
    import ctypes

    kernel = ctypes.windll.kernel32  # type: ignore[attr-defined]
    out = []
    mask = kernel.GetLogicalDrives()
    for i in range(26):
        if not mask & (1 << i):
            continue
        root = f"{chr(ord('A') + i)}:\\"
        if kernel.GetDriveTypeW(root) != 2:  # DRIVE_REMOVABLE
            continue
        label = ctypes.create_unicode_buffer(261)
        fs = ctypes.create_unicode_buffer(261)
        ok = kernel.GetVolumeInformationW(root, label, 261, None, None, None, fs, 261)
        if not ok:
            continue  # a card reader with no card in it
        free, size = _usage(Path(root))
        name = label.value or "Removable drive"
        out.append(Drive(Path(root), f"{name} ({root[:2]})", fs.value.lower(), free, size))
    return out


def find_drives() -> list[Drive]:
    """The removable drives plugged in now, FAT32 ones first."""
    if sys.platform.startswith("linux"):
        drives = _linux()
    elif sys.platform == "darwin":
        drives = _macos()
    elif sys.platform == "win32":
        drives = _windows()
    else:
        drives = []
    return sorted(drives, key=lambda d: (not d.fat, str(d.path)))


def describe_path(path: Path) -> Drive:
    """A folder given by hand, described as a drive (its format unknown
    unless it's one of the removable drives found)."""
    for d in find_drives():
        if Path(path).resolve() == d.path.resolve():
            return d
    free, size = _usage(Path(path))
    return Drive(Path(path), Path(path).name or str(path), "", free, size)

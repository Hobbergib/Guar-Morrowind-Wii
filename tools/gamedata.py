"""The maintainer's own Morrowind files, for testing Guar with the real game
in Claude Code's cloud sessions. Never put them in this repository.

The maintainer keeps them in a private GitHub repository, as one file of its
release "data": the Data Files folder (without Video) and Morrowind.ini. Its
README says how that file is made. With the repository attached to the
session:

  python3 tools/gamedata.py fetch [--repo OWNER/NAME] [--dest DIR]
      downloads the file with the GitHub CLI (gh api), checks it against the
      release's size and SHA-256, unpacks it under DIR (default
      ~/.cache/guar/gamedata, outside the repository) and prints the Data
      Files folder, for guarconv's --data. A second run reuses what it has.

  python3 tools/gamedata.py mods [--clones DIR]
      the recommended mods (tools/converter/optin.py) taken from git clones
      of their repositories at the pinned commits (cloned into DIR, default
      ~/.cache/guar/clones, unless there already), laid out as the setup
      program's download leaves them, and the "recommended" profile written
      by the setup program's own code. For sessions that reach GitHub's git
      but not its API, which the setup program downloads through.
"""

from __future__ import annotations

import argparse
import hashlib
import io
import json
import os
import shutil
import stat
import subprocess
import sys
import tarfile
from pathlib import Path, PurePosixPath

sys.path.insert(0, str(Path(__file__).resolve().parent / "converter"))
import optin  # noqa: E402  (tools/converter/optin.py)

DEFAULT_REPO = "Hobbergib/guar-gamedata"
TAG = "data"
ASSET = "guar-gamedata.tar.gz"
CACHE = Path.home() / ".cache" / "guar"
UNPACKED = ".guar-unpacked"  # in the unpacked folder: the archive's SHA-256


class GameDataError(Exception):
    pass


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def safe_members(archive: tarfile.TarFile) -> list[tarfile.TarInfo]:
    """The archive's files and folders; refuses links, devices and names
    that would land outside the folder it's unpacked into."""
    members = archive.getmembers()
    for m in members:
        parts = PurePosixPath(m.name).parts
        if m.name.startswith(("/", "\\")) or ".." in parts or ":" in m.name:
            raise GameDataError(f"refusing {m.name!r}: outside the folder")
        if not (m.isfile() or m.isdir()):
            raise GameDataError(f"refusing {m.name!r}: not a file or folder")
    return members


def remove_tree(path: Path) -> None:
    """shutil.rmtree, making read-only files writable as it goes: git keeps
    its objects read-only, and Windows won't delete a read-only file."""

    def retry(func, name, _exc):
        os.chmod(name, stat.S_IWRITE)
        func(name)

    if sys.version_info >= (3, 12):
        shutil.rmtree(path, onexc=retry)
    else:
        shutil.rmtree(path, onerror=retry)


def unpack(archive: Path, target: Path) -> None:
    """The archive's contents in target (replacing what was there)."""
    part = target.with_name(target.name + ".part")
    if part.exists():
        remove_tree(part)
    part.mkdir(parents=True)
    with tarfile.open(archive, "r:*") as tar:
        members = safe_members(tar)
        if hasattr(tarfile, "data_filter"):
            tar.extractall(part, members=members, filter="data")
        else:
            tar.extractall(part, members=members)
    if target.exists():
        remove_tree(target)
    part.replace(target)


def data_files(root: Path) -> Path:
    """The unpacked Data Files folder (the one holding Morrowind.esm)."""
    for folder in [root, *sorted(p for p in root.iterdir() if p.is_dir())]:
        if (folder / "Morrowind.esm").is_file():
            return folder
    raise GameDataError(f"no Morrowind.esm in {root} or a folder in it")


def gh(*args: str, out=None) -> bytes:
    try:
        done = subprocess.run(
            ["gh", "api", *args],
            stdout=out if out is not None else subprocess.PIPE,
            stderr=subprocess.PIPE,
            check=True,
        )
    except FileNotFoundError:
        raise GameDataError("the GitHub CLI (gh) isn't installed") from None
    except subprocess.CalledProcessError as e:
        message = e.stderr.decode(errors="replace").strip()
        raise GameDataError(f"gh api {args[-1]}: {message}") from None
    return done.stdout or b""


def fetch(repo: str, dest: Path) -> Path:
    """Downloads (if needed) and unpacks the release's file; returns the
    Data Files folder."""
    release = json.loads(gh(f"repos/{repo}/releases/tags/{TAG}"))
    asset = next((a for a in release.get("assets", []) if a["name"] == ASSET), None)
    if asset is None:
        raise GameDataError(f"{repo}'s release {TAG!r} has no {ASSET}")
    want = (asset.get("digest") or "").removeprefix("sha256:") or None
    dest.mkdir(parents=True, exist_ok=True)
    archive = dest / ASSET

    def good() -> bool:
        if not archive.is_file() or archive.stat().st_size != asset["size"]:
            return False
        return want is None or sha256(archive) == want

    if not good():
        print(f"downloading {ASSET} ({asset['size'] / 1e6:.0f} MB) from {repo}")
        part = dest / (ASSET + ".part")
        with part.open("wb") as f:
            gh(
                "-H",
                "Accept: application/octet-stream",
                f"repos/{repo}/releases/assets/{asset['id']}",
                out=f,
            )
        part.replace(archive)
        if not good():
            raise GameDataError(f"{ASSET} didn't download whole (its size or SHA-256 differs)")
    digest = want or sha256(archive)
    target = dest / "Morrowind"
    stamp = target / UNPACKED
    if not (stamp.is_file() and stamp.read_text(encoding="utf-8").strip() == digest):
        print(f"unpacking into {target}")
        unpack(archive, target)
        stamp.write_text(digest + "\n", encoding="utf-8")
    return data_files(target)


def git(*args: str, cwd: Path | None = None) -> bytes:
    return subprocess.run(["git", *args], cwd=cwd, capture_output=True, check=True).stdout


def lay_out_mods(
    clones: Path,
    root: Path | None = None,
    profile_dir: Path | None = None,
) -> Path:
    """Each mod's folders from its clone at the pinned commit, where the
    setup program's download puts them (with its stamp), then the profile
    by optin's own code (which finds nothing left to download)."""
    root = root if root is not None else optin.mods_dir()
    for source in optin.RECOMMENDED:
        target = root / f"{source.key}-{source.commit[:7]}"
        stamp = target / optin.COMPLETE
        if stamp.is_file() and stamp.read_text(encoding="utf-8").strip() == source.commit:
            continue
        clone = clones / source.repo
        if not (clone / ".git").exists():
            clone.mkdir(parents=True, exist_ok=True)
            git("init", "--quiet", cwd=clone)
            git("remote", "add", "origin", f"https://github.com/{source.repo}", cwd=clone)
        try:
            git("cat-file", "-e", f"{source.commit}^{{commit}}", cwd=clone)
        except subprocess.CalledProcessError:
            print(f"fetching {source.repo} at {source.commit[:7]}")
            git("fetch", "--quiet", "--depth", "1", "origin", source.commit, cwd=clone)
        tar_bytes = git("archive", "--format=tar", source.commit, "--", *source.folders, cwd=clone)
        if target.exists():
            remove_tree(target)
        target.mkdir(parents=True)
        with tarfile.open(fileobj=io.BytesIO(tar_bytes)) as tar:
            members = safe_members(tar)
            tar.extractall(target, members=members)
        files = sum(1 for m in members if m.isfile())
        stamp.write_text(source.commit + "\n", encoding="utf-8")
        print(f"{source.title} {source.version}: {files} files")

    def refuse(url: str) -> bytes:
        raise GameDataError(f"would download {url}: a mod's folder is incomplete")

    return optin.ensure_recommended(fetch=refuse, root=root, profile_dir=profile_dir)


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(
        description=__doc__.splitlines()[0], formatter_class=argparse.RawDescriptionHelpFormatter
    )
    sub = p.add_subparsers(dest="command", required=True)
    f = sub.add_parser("fetch", help="download and unpack the game's files")
    f.add_argument(
        "--repo", default=DEFAULT_REPO, help=f"the private repository (default {DEFAULT_REPO})"
    )
    f.add_argument("--dest", type=Path, default=CACHE / "gamedata", help="where to keep them")
    m = sub.add_parser("mods", help="the recommended mods from git clones, and their profile")
    m.add_argument(
        "--clones", type=Path, default=CACHE / "clones", help="the clones, as DIR/owner/name"
    )
    args = p.parse_args(argv)
    try:
        if args.command == "fetch":
            print(fetch(args.repo, args.dest))
        else:
            print(lay_out_mods(args.clones))
    except GameDataError as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

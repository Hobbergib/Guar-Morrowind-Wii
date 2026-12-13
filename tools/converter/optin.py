"""The recommended opt-in set (docs/roadmap.md, Phase 8): mods that make
Morrowind lighter for the Wii, which the setup program offers with one
question and downloads itself.

* The Morrowind Optimization Patch's core folder (cleaner meshes) and
  Project Atlas's core and vanilla textures (texture atlases: fewer draw
  calls). Measured with `budget` on the whole game (docs/status.md): about
  a quarter fewer draw calls, the same triangles, less memory.
* Each is pinned to one commit of its official GitHub repository, and only
  the folders Guar uses are fetched, file by file (no git needed): GitHub's
  file list for that commit, then each file from raw.githubusercontent.com,
  checked against the list's git hash. An interrupted download goes on
  where it stopped; a finished one is never fetched again.
* They're kept in Guar's settings folder (mods/), and a saved profile,
  "recommended", names their folders in load order (the patch first, then
  Atlas, as Atlas asks), so every build after that can use them by name.

Mods only on purpose (the content policy): nothing is downloaded or used
unless the player says yes, or a build asks for them (install
--recommended).
"""

from __future__ import annotations

import concurrent.futures
import functools
import hashlib
import json
import ssl
import time
import urllib.error
import urllib.parse
import urllib.request
from dataclasses import dataclass
from pathlib import Path
from typing import Callable

from profiles import profiles_dir

API = "https://api.github.com"
RAW = "https://raw.githubusercontent.com"
USER_AGENT = "guar-setup"  # GitHub's API wants one; nothing about the player
PROFILE_NAME = "recommended"
COMPLETE = ".guar-complete"  # in a mod's folder: the commit fully downloaded
WORKERS = 8
TRIES = 3


class OptInError(Exception):
    pass


@dataclass(frozen=True)
class ModSource:
    key: str  # its folder in mods/
    title: str
    repo: str  # owner/name on GitHub
    commit: str  # the pinned commit
    version: str  # as its makers name it
    folders: tuple[str, ...]  # the ones Guar uses, in load order (later wins)
    size_mb: int  # about how much those folders are


RECOMMENDED = (
    ModSource(
        "morrowind-optimization-patch",
        "Morrowind Optimization Patch",
        "mop-org/morrowind-optimization-patch",
        "33f9e9b069fc770c37fc575a9956bd39e00a59a0",
        "33f9e9b",
        ("00 Core",),
        131,
    ),
    ModSource(
        "project-atlas",
        "Project Atlas",
        "melchiordahrk/project-atlas",
        "68a838650fb177afb5e6a63c558dc4ae6bf29b56",
        "0.7.5",
        ("00 Core", "01 Textures - Vanilla"),
        29,
    ),
)

QUESTION = (
    "Recommended for the Wii: two community mods that make Morrowind's models lighter to "
    "draw, looking the same (the Morrowind Optimization Patch and Project Atlas: about a "
    f"quarter fewer draw calls). Downloaded once from GitHub, about "
    f"{sum(m.size_mb for m in RECOMMENDED)} MB. Use them?"
)

Fetch = Callable[[str], bytes]


def mods_dir() -> Path:
    """Where downloaded mods live: beside the profiles, in Guar's settings."""
    return profiles_dir().parent / "mods"


# The system's certificates, where Linux and macOS keep them: the setup
# program is a bundled Python (PyInstaller), whose own idea of where they
# are comes from the machine that built it, so HTTPS would fail without.
CA_FILES = (
    "/etc/ssl/certs/ca-certificates.crt",  # Debian, Ubuntu, Arch
    "/etc/pki/tls/certs/ca-bundle.crt",  # Fedora
    "/etc/ssl/ca-bundle.pem",  # openSUSE
    "/etc/ssl/cert.pem",  # macOS, Alpine
)


@functools.lru_cache(maxsize=1)
def ssl_context() -> ssl.SSLContext:
    """Python's default (on Windows, the system's store) plus the system's
    certificate files that exist."""
    context = ssl.create_default_context()
    for path in CA_FILES:
        if Path(path).is_file():
            try:
                context.load_verify_locations(cafile=path)
            except (ssl.SSLError, OSError):
                pass
    return context


def http_fetch(url: str) -> bytes:
    """GET url, a few tries over network trouble."""
    request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    for attempt in range(TRIES):
        try:
            with urllib.request.urlopen(request, timeout=60, context=ssl_context()) as response:
                return response.read()
        except urllib.error.HTTPError as e:
            if e.code in (403, 429) and "api.github.com" in url:
                raise OptInError(
                    "GitHub's download limit for this connection is used up for now "
                    "(it resets within the hour); try again later"
                ) from e
            if e.code < 500 or attempt == TRIES - 1:
                raise OptInError(f"{url}: {e.code} {e.reason}") from e
        except (urllib.error.URLError, OSError) as e:
            if attempt == TRIES - 1:
                raise OptInError(f"couldn't download {url}: {e}") from e
        time.sleep(1.0 + attempt)
    raise OptInError(f"couldn't download {url}")


def blob_hash(data: bytes) -> str:
    """git's hash of a file's contents (what GitHub's file list gives)."""
    return hashlib.sha1(b"blob %d\0" % len(data) + data).hexdigest()


def file_list(source: ModSource, fetch: Fetch) -> list[tuple[str, str, int]]:
    """(path, git hash, size) of every file in the folders Guar uses, at
    the pinned commit."""
    url = f"{API}/repos/{source.repo}/git/trees/{source.commit}?recursive=1"
    try:
        tree = json.loads(fetch(url))
    except ValueError as e:
        raise OptInError(f"{source.title}: GitHub's file list didn't read ({e})") from e
    if tree.get("truncated"):
        raise OptInError(f"{source.title}: GitHub's file list came back cut short")
    prefixes = tuple(folder + "/" for folder in source.folders)
    files = [
        (e["path"], e["sha"], e["size"])
        for e in tree.get("tree", ())
        if e.get("type") == "blob" and e["path"].startswith(prefixes)
    ]
    if not files:
        raise OptInError(f"{source.title}: none of {', '.join(source.folders)} at that commit")
    return files


def _have(path: Path, sha: str, size: int) -> bool:
    try:
        return path.stat().st_size == size and blob_hash(path.read_bytes()) == sha
    except OSError:
        return False


def download(
    source: ModSource,
    root: Path,
    fetch: Fetch = http_fetch,
    progress: Callable[[str], None] = print,
) -> Path:
    """The mod's folders under root/<key>-<commit>, downloaded if they
    aren't complete there; returns that folder."""
    target = root / f"{source.key}-{source.commit[:7]}"
    stamp = target / COMPLETE
    if stamp.is_file() and stamp.read_text(encoding="utf-8").strip() == source.commit:
        return target
    files = file_list(source, fetch)
    todo = [(p, sha, size) for p, sha, size in files if not _have(target / p, sha, size)]
    total = sum(size for _p, _sha, size in todo)
    progress(
        f"{source.title} {source.version}: {len(todo)} of {len(files)} files to download "
        f"({total / 1e6:.0f} MB)"
    )

    def one(item: tuple[str, str, int]) -> int:
        path, sha, size = item
        url = f"{RAW}/{source.repo}/{source.commit}/{urllib.parse.quote(path)}"
        data = fetch(url)
        if len(data) != size or blob_hash(data) != sha:
            raise OptInError(f"{source.title}: {path} didn't download whole (try again)")
        out = target / path
        out.parent.mkdir(parents=True, exist_ok=True)
        part = out.with_name(out.name + ".part")
        part.write_bytes(data)
        part.replace(out)
        return size

    done = 0
    with concurrent.futures.ThreadPoolExecutor(WORKERS) as pool:
        for i, size in enumerate(pool.map(one, todo), 1):
            done += size
            if i % 500 == 0 or i == len(todo):
                progress(f"  {i}/{len(todo)} files, {done / 1e6:.0f} MB")
    target.mkdir(parents=True, exist_ok=True)
    stamp.write_text(source.commit + "\n", encoding="utf-8")
    return target


def profile_text(folders: list[Path]) -> str:
    lines = [
        f'# Guar profile "{PROFILE_NAME}": the recommended opt-in set, written by the',
        "# setup program (tools/converter/optin.py). Official content comes first,",
        "# then these folders, the later winning:",
    ]
    for source in RECOMMENDED:
        lines.append(f"#   {source.title} {source.version} (github.com/{source.repo})")
    lines += [f"data={quote_cfg(str(folder))}" for folder in folders]
    return "\n".join(lines) + "\n"


def quote_cfg(value: str) -> str:
    """A path quoted as openmw.cfg (and a profile) quotes it: & escapes &
    and " (install.unquote_cfg reads it back)."""
    return '"' + value.replace("&", "&&").replace('"', '&"') + '"'


def ensure_recommended(
    fetch: Fetch = http_fetch,
    progress: Callable[[str], None] = print,
    root: Path | None = None,
    profile_dir: Path | None = None,
) -> Path:
    """Downloads what's missing of the set and writes its profile; returns
    the profile's path."""
    root = root if root is not None else mods_dir()
    folders = []
    for source in RECOMMENDED:
        base = download(source, root, fetch, progress)
        folders += [base / folder for folder in source.folders]
    path = (profile_dir if profile_dir is not None else profiles_dir()) / f"{PROFILE_NAME}.cfg"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(profile_text(folders), encoding="utf-8")
    return path

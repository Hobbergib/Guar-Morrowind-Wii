"""Puts a release together: the setup program (the converter, bundled by
PyInstaller), Guar's Homebrew Channel app beside it, and the player's
guide, in a folder and a zip:

    Guar-<name>/
        guar-setup (guar-setup.exe on Windows)
        apps/guar/boot.dol, meta.xml, icon.png
        README.txt   (docs/install.md)

Usage (CI's release workflow runs it):
  python3 tools/make_release.py --setup dist/guar-setup --app dist/apps/guar \\
      --name linux --out release
"""

import argparse
import shutil
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GUIDE = ROOT / "docs" / "install.md"


def make_release(setup: Path, app: Path, name: str, out: Path) -> Path:
    """The release's folder in out, and Guar-<name>.zip beside it; returns
    the zip."""
    for needed in (setup, app / "boot.dol", app / "meta.xml"):
        if not needed.is_file():
            raise SystemExit(f"error: {needed} is missing")
    folder = out / f"Guar-{name}"
    if folder.exists():
        shutil.rmtree(folder)
    (folder / "apps" / "guar").mkdir(parents=True)
    shutil.copy2(setup, folder / setup.name)
    (folder / setup.name).chmod(0o755)
    for f in app.iterdir():
        if f.is_file():
            shutil.copy2(f, folder / "apps" / "guar" / f.name)
    shutil.copyfile(GUIDE, folder / "README.txt")
    archive = out / f"Guar-{name}.zip"
    _zip(folder, out, archive, runnable=folder / setup.name)
    return archive


def _zip(folder: Path, root: Path, archive: Path, runnable: Path) -> None:
    """folder into archive, named from root, with Unix permissions written
    in whatever system makes it (Windows has none to copy): runnable gets
    rwxr-xr-x, so it runs once unzipped on Linux and macOS."""
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as z:
        for path in sorted(folder.rglob("*")):
            if not path.is_file():
                continue
            info = zipfile.ZipInfo.from_file(path, path.relative_to(root).as_posix())
            info.create_system = 3  # Unix, so unzip tools read the permissions
            mode = 0o755 if path == runnable else 0o644
            info.external_attr = (0o100000 | mode) << 16
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, path.read_bytes())


def main(argv=None) -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--setup", type=Path, required=True, help="the bundled setup program")
    p.add_argument("--app", type=Path, required=True, help="the apps/guar folder (make package)")
    p.add_argument("--name", required=True, help="what the release is for, e.g. linux")
    p.add_argument("--out", type=Path, default=Path("release"))
    args = p.parse_args(argv)
    args.out.mkdir(parents=True, exist_ok=True)
    print(f"made {make_release(args.setup, args.app, args.name, args.out)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

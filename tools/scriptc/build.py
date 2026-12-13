"""Builds scriptc (the converter's script compiler, scriptc.cpp with
OpenMW's compiler) with the host's C++ compiler, on any OS, without make:
for CI on Windows and macOS, and the release's setup programs, which carry
it inside them (tools/converter/scripts.py finds it there).

The compiler is $CXX, else c++ (Linux, macOS) or g++ (Windows: MinGW-w64).
With --portable, the C++ runtime is linked in (and on Windows everything),
so the program runs on PCs without that compiler's libraries.

Usage: python tools/scriptc/build.py [--portable] [--out FILE]
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
OPENMW = HERE.parents[1] / "third_party" / "openmw"
EXE = "scriptc.exe" if os.name == "nt" else "scriptc"


def sources() -> list[Path]:
    """scriptc.cpp and the parts of OpenMW it needs (as the Makefile has them)."""
    components = OPENMW / "components"
    return [
        HERE / "scriptc.cpp",
        *sorted((components / "compiler").glob("*.cpp")),
        components / "misc" / "messageformatparser.cpp",
    ]


def compiler() -> str:
    cxx = os.environ.get("CXX") or ("g++" if os.name == "nt" else "c++")
    if shutil.which(cxx) is None:
        raise SystemExit(f"error: no C++ compiler ({cxx}): install one, or set CXX")
    return cxx


def link_flags(portable: bool) -> list[str]:
    if not portable:
        return []
    if os.name == "nt":
        return ["-static"]  # no MinGW DLLs beside it
    if sys.platform == "darwin":
        return []  # libc++ is part of macOS
    return ["-static-libstdc++", "-static-libgcc"]


def build(out: Path, portable: bool = False) -> Path:
    cxx = compiler()
    objects_dir = out.parent / "obj-portable" if portable else out.parent / "obj"
    objects_dir.mkdir(parents=True, exist_ok=True)
    flags = ["-std=c++20", "-O2", "-w", "-I", str(OPENMW)]

    def compile_one(source: Path) -> Path:
        obj = objects_dir / (source.stem + ".o")  # every time: a few seconds in all
        subprocess.run([cxx, *flags, "-c", "-o", str(obj), str(source)], check=True)
        return obj

    with ThreadPoolExecutor(max_workers=os.cpu_count() or 2) as pool:
        objects = list(pool.map(compile_one, sources()))
    subprocess.run([cxx, "-o", str(out), *map(str, objects), *link_flags(portable)], check=True)
    return out


def main(argv=None) -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--out", type=Path, default=HERE / "build" / EXE)
    p.add_argument("--portable", action="store_true", help="link the C++ runtime in")
    args = p.parse_args(argv)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    try:
        print(f"built {build(args.out, args.portable)}")
    except subprocess.CalledProcessError as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

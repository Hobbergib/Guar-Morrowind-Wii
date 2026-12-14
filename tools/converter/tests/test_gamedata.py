"""tools/gamedata.py: unpacking the maintainer's game files safely, and the
recommended mods laid out from git clones as the setup program leaves them."""

from __future__ import annotations

import io
import shutil
import subprocess
import sys
import tarfile
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
import gamedata  # noqa: E402  (tools/gamedata.py)
import optin  # noqa: E402


def make_tar(path: Path, entries: list[tuple[str, bytes | None, bytes]]) -> None:
    """entries: (name, data or None for a folder, kind) with kind b"f", b"d" or b"l"."""
    with tarfile.open(path, "w:gz") as tar:
        for name, data, kind in entries:
            info = tarfile.TarInfo(name)
            if kind == b"d":
                info.type = tarfile.DIRTYPE
                tar.addfile(info)
            elif kind == b"l":
                info.type = tarfile.SYMTYPE
                info.linkname = "/etc/passwd"
                tar.addfile(info)
            else:
                info.size = len(data)
                tar.addfile(info, io.BytesIO(data))


class UnpackTest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        self.addCleanup(gamedata.remove_tree, self.tmp)

    def test_the_game_folder(self):
        archive = self.tmp / "a.tar.gz"
        make_tar(
            archive,
            [
                ("Data Files", None, b"d"),
                ("Data Files/Morrowind.esm", b"TES3", b"f"),
                ("Data Files/Fonts/x.fnt", b"fnt", b"f"),
                ("Morrowind.ini", b"[General]", b"f"),
            ],
        )
        target = self.tmp / "Morrowind"
        gamedata.unpack(archive, target)
        self.assertEqual((target / "Morrowind.ini").read_bytes(), b"[General]")
        self.assertEqual(gamedata.data_files(target), target / "Data Files")
        # Unpacking again replaces what was there.
        (target / "stale").write_text("x")
        gamedata.unpack(archive, target)
        self.assertFalse((target / "stale").exists())

    def test_names_outside_the_folder_are_refused(self):
        for name in ("../escape", "/abs/path", "Data Files/../../escape", "C:/x"):
            with self.subTest(name=name):
                archive = self.tmp / "bad.tar.gz"
                make_tar(archive, [(name, b"x", b"f")])
                with self.assertRaises(gamedata.GameDataError):
                    gamedata.unpack(archive, self.tmp / "out")
                self.assertFalse((self.tmp / "escape").exists())

    def test_links_are_refused(self):
        archive = self.tmp / "link.tar.gz"
        make_tar(archive, [("Data Files/Morrowind.esm", None, b"l")])
        with self.assertRaises(gamedata.GameDataError):
            gamedata.unpack(archive, self.tmp / "out")

    def test_no_game(self):
        (self.tmp / "empty").mkdir()
        with self.assertRaises(gamedata.GameDataError):
            gamedata.data_files(self.tmp / "empty")


def run_git(cwd: Path, *args: str) -> str:
    return subprocess.run(
        ["git", "-c", "user.name=t", "-c", "user.email=t@example.invalid", *args],
        cwd=cwd,
        check=True,
        capture_output=True,
        text=True,
    ).stdout.strip()


@unittest.skipUnless(shutil.which("git"), "needs git")
class ModsTest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        self.addCleanup(gamedata.remove_tree, self.tmp)
        # A made-up mod's repository: the pinned commit has the folders,
        # a later one changes them (which mustn't be used).
        self.clone = self.tmp / "clones" / "someone" / "a-mod"
        self.clone.mkdir(parents=True)
        run_git(self.clone, "init", "--quiet")
        (self.clone / "00 Core" / "meshes").mkdir(parents=True)
        (self.clone / "00 Core" / "meshes" / "a.nif").write_bytes(b"pinned")
        (self.clone / "01 Extra").mkdir()
        (self.clone / "01 Extra" / "b.dds").write_bytes(b"extra")
        (self.clone / "README.md").write_text("not a mod folder")
        run_git(self.clone, "add", "-A")
        run_git(self.clone, "commit", "--quiet", "-m", "pinned")
        self.pinned = run_git(self.clone, "rev-parse", "HEAD")
        (self.clone / "00 Core" / "meshes" / "a.nif").write_bytes(b"later")
        run_git(self.clone, "commit", "--quiet", "-am", "later")
        self.source = optin.ModSource(
            "a-mod", "A Mod", "someone/a-mod", self.pinned, "1.0", ("00 Core", "01 Extra"), 1
        )

    def lay_out(self):
        with mock.patch.object(optin, "RECOMMENDED", (self.source,)):
            return gamedata.lay_out_mods(
                self.tmp / "clones", root=self.tmp / "mods", profile_dir=self.tmp / "profiles"
            )

    def test_the_pinned_commit_where_the_download_puts_it(self):
        profile = self.lay_out()
        target = self.tmp / "mods" / f"a-mod-{self.pinned[:7]}"
        self.assertEqual((target / "00 Core" / "meshes" / "a.nif").read_bytes(), b"pinned")
        self.assertEqual((target / "01 Extra" / "b.dds").read_bytes(), b"extra")
        self.assertFalse((target / "README.md").exists())
        self.assertEqual((target / optin.COMPLETE).read_text().strip(), self.pinned)
        text = profile.read_text()
        self.assertIn(optin.quote_cfg(str(target / "00 Core")), text)
        self.assertLess(text.index("00 Core"), text.index("01 Extra"))

    def test_a_second_run_downloads_nothing(self):
        self.lay_out()
        gamedata.remove_tree(self.clone)  # no clone needed once laid out (read-only objects)
        self.lay_out()

    def test_an_incomplete_folder_is_redone(self):
        self.lay_out()
        target = self.tmp / "mods" / f"a-mod-{self.pinned[:7]}"
        (target / optin.COMPLETE).unlink()
        (target / "00 Core" / "meshes" / "a.nif").write_bytes(b"half")
        self.lay_out()
        self.assertEqual((target / "00 Core" / "meshes" / "a.nif").read_bytes(), b"pinned")


if __name__ == "__main__":
    unittest.main()

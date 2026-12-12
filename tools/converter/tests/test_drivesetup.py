"""Tests for guarconv install: finding drives (drives.py), Guar's app files
(drivesetup.py), and the whole install onto a folder standing in for a
drive, with tests/game/make_world.py's made-up game."""

import io
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools" / "converter"))
sys.path.insert(0, str(ROOT / "tests" / "game"))
sys.path.insert(0, str(ROOT / "tools"))

import drivesetup  # noqa: E402
import guarconv  # noqa: E402
import make_release  # noqa: E402
from drives import Drive, parse_macos_mount, parse_mounts  # noqa: E402
from pack import PackReader  # noqa: E402

PROC_MOUNTS = """\
/dev/nvme0n1p2 / btrfs rw,relatime 0 0
proc /proc proc rw,nosuid 0 0
/dev/sdb1 /run/media/user/WII vfat rw,nosuid,nodev,uid=1000 0 0
/dev/sdc1 /run/media/user/My\\040Stick exfat rw,nosuid 0 0
/dev/sdd1 /media/OLD vfat rw 0 0
/dev/sda1 /mnt/backup ext4 rw 0 0
"""

MAC_MOUNT = """\
/dev/disk3s1s1 on / (apfs, sealed, local, read-only, journaled)
/dev/disk4s1 on /Volumes/WII (msdos, local, nodev, nosuid, noowners)
/dev/disk5s1 on /Volumes/Big Disk (exfat, local, nodev, nosuid)
"""


def write_app(folder: Path, icon: bool = True) -> None:
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "boot.dol").write_bytes(b"dol")
    (folder / "meta.xml").write_text("<app/>")
    if icon:
        (folder / "icon.png").write_bytes(b"png")


class DrivesTest(unittest.TestCase):
    def test_removable_mounts_on_linux(self):
        found = parse_mounts(PROC_MOUNTS)
        self.assertEqual(
            found,
            [
                (Path("/run/media/user/WII"), "vfat"),
                (Path("/run/media/user/My Stick"), "exfat"),  # \040 is a space
                (Path("/media/OLD"), "vfat"),
            ],
        )

    def test_filesystems_on_macos(self):
        found = parse_macos_mount(MAC_MOUNT)
        self.assertEqual(found["/Volumes/WII"], "msdos")
        self.assertEqual(found["/Volumes/Big Disk"], "exfat")

    def test_only_fat_is_ready(self):
        fat = Drive(Path("/media/WII"), "WII", "vfat", 2 * 10**9, 8 * 10**9)
        exfat = Drive(Path("/media/X"), "X", "exfat", 2 * 10**9, 8 * 10**9)
        self.assertTrue(fat.fat)
        self.assertFalse(exfat.fat)
        self.assertIn("2.0 GB free of 8.0 GB", fat.describe())
        self.assertIn("can't read it", exfat.describe())


class AppFilesTest(unittest.TestCase):
    def test_a_release_folder_beside_the_program(self):
        with tempfile.TemporaryDirectory() as tmp:
            write_app(Path(tmp) / "apps" / "guar")
            files = drivesetup.app_files(program_dir=Path(tmp), repo=Path(tmp) / "nothing")
            self.assertEqual(sorted(files), ["boot.dol", "icon.png", "meta.xml"])

    def test_a_checkout_of_the_repository(self):
        with tempfile.TemporaryDirectory() as tmp:
            repo = Path(tmp)
            (repo / "guar.dol").write_bytes(b"dol")
            (repo / "hbc").mkdir()
            (repo / "hbc" / "meta.xml").write_text("<app/>")
            files = drivesetup.app_files(repo=repo)
            self.assertEqual(files["boot.dol"], repo / "guar.dol")
            self.assertNotIn("icon.png", files)  # optional

    def test_no_build(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.assertIsNone(drivesetup.app_files(repo=Path(tmp)))

    def test_copied_to_apps_guar(self):
        with tempfile.TemporaryDirectory() as tmp:
            write_app(Path(tmp) / "src")
            files = {n: Path(tmp) / "src" / n for n in ("boot.dol", "meta.xml", "icon.png")}
            target = drivesetup.copy_app(files, Path(tmp) / "card")
            self.assertEqual(target, Path(tmp) / "card" / "apps" / "guar")
            self.assertEqual((target / "boot.dol").read_bytes(), b"dol")


class ReleaseTest(unittest.TestCase):
    def test_the_zip_a_player_downloads(self):
        import zipfile

        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            setup = tmp / "guar-setup"
            setup.write_bytes(b"program")
            write_app(tmp / "app")
            archive = make_release.make_release(setup, tmp / "app", "linux", tmp / "out")
            with zipfile.ZipFile(archive) as z:
                names = sorted(z.namelist())
                mode = z.getinfo("Guar-linux/guar-setup").external_attr >> 16
            self.assertIn("Guar-linux/apps/guar/boot.dol", names)
            self.assertIn("Guar-linux/README.txt", names)
            self.assertTrue(mode & 0o111)  # it runs once unzipped

    def test_without_the_app(self):
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / "guar-setup").write_bytes(b"program")
            with self.assertRaises(SystemExit):
                make_release.make_release(
                    Path(tmp) / "guar-setup", Path(tmp) / "none", "linux", Path(tmp) / "out"
                )


class InstallTest(unittest.TestCase):
    """The whole install, onto a folder, with the made-up game."""

    @classmethod
    def setUpClass(cls):
        import make_world

        cls.tmp = tempfile.TemporaryDirectory()
        cls.game = Path(cls.tmp.name) / "Data Files"
        with redirect_stdout(io.StringIO()):
            make_world.main(cls.game)
        cls.app = Path(cls.tmp.name) / "release"
        write_app(cls.app)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def install(self, *extra):
        files = {n: self.app / n for n in ("boot.dol", "meta.xml", "icon.png")}
        out, err = io.StringIO(), io.StringIO()
        with mock.patch.object(drivesetup, "app_files", return_value=files):
            with redirect_stdout(out), redirect_stderr(err):
                code = guarconv.main(["install", "--data", str(self.game), "--no-music", *extra])
        return code, out.getvalue(), err.getvalue()

    def test_puts_the_app_and_the_pack_on_the_drive(self):
        with tempfile.TemporaryDirectory() as card:
            code, out, err = self.install("--drive", card, "--yes")
            self.assertEqual(code, 0, err)
            self.assertTrue((Path(card) / "apps" / "guar" / "boot.dol").is_file())
            self.assertTrue((Path(card) / "apps" / "guar" / "icon.png").is_file())
            pack = PackReader(Path(card) / "guar" / "data" / "guar.pak")
            self.assertIsNotNone(pack.find("pack/cells.txt"))
            self.assertIn("Done.", out)

    def test_without_a_drive(self):
        with mock.patch.object(guarconv, "find_drives", return_value=[]):
            code, _out, err = self.install("--yes")
        self.assertEqual(code, 1)
        self.assertIn("no SD card or USB drive found", err)

    def test_two_drives_and_no_one_to_ask(self):
        drives = [
            Drive(Path("/media/A"), "A", "vfat", 10**9, 10**9),
            Drive(Path("/media/B"), "B", "vfat", 10**9, 10**9),
        ]
        with mock.patch.object(guarconv, "find_drives", return_value=drives):
            code, out, err = self.install("--yes")
        self.assertEqual(code, 1)
        self.assertIn(f"2. B at {Path('/media/B')}", out)  # as each system writes it
        self.assertIn("choose with --drive", err)

    def test_no_game(self):
        with tempfile.TemporaryDirectory() as card, tempfile.TemporaryDirectory() as empty:
            out, err = io.StringIO(), io.StringIO()
            with redirect_stdout(out), redirect_stderr(err):
                code = guarconv.main(["install", "--data", empty, "--drive", card, "--yes"])
            self.assertEqual(code, 1)
            self.assertIn("no Morrowind.esm", err.getvalue())


if __name__ == "__main__":
    unittest.main()

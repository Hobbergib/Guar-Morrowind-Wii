"""Tests for finding the Morrowind install and for profiles (the content
policy in docs/roadmap.md)."""

import contextlib
import io
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import guarconv  # noqa: E402
import profiles  # noqa: E402
from install import InstallError, data_files, find_installs, steam_libraries  # noqa: E402
from profiles import Profile, ProfileError, load_profile, parse_profile, resolve  # noqa: E402
from test_nif import barrel  # noqa: E402


def make_install(folder: Path, *names: str) -> Path:
    folder.mkdir(parents=True, exist_ok=True)
    for name in ("Morrowind.esm",) + names:
        (folder / name).write_bytes(b"")
    return folder


class InstallTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.home = Path(self._tmp.name)

    def tearDown(self):
        self._tmp.cleanup()

    def test_explicit_folder_or_the_game_folder_above_it(self):
        data = make_install(self.home / "Morrowind" / "Data Files")
        self.assertEqual(data_files(data), (data, "--data"))
        self.assertEqual(data_files(self.home / "Morrowind"), (data, "--data"))
        with self.assertRaisesRegex(InstallError, "no Morrowind.esm"):
            data_files(self.home)

    def test_names_match_without_case(self):
        data = self.home / "Morrowind" / "data files"
        data.mkdir(parents=True)
        (data / "morrowind.ESM").write_bytes(b"")
        self.assertEqual(data_files(self.home / "Morrowind")[0], data)

    def test_steam_library_folders(self):
        root = self.home / "Steam"
        (root / "steamapps").mkdir(parents=True)
        (root / "steamapps" / "libraryfolders.vdf").write_text(
            '"libraryfolders"\n{\n\t"0"\n\t{\n\t\t"path"\t\t"/mnt/games/SteamLibrary"\n'
            '\t}\n\t"1"\n\t{\n\t\t"path"\t\t"D:\\\\Steam Library"\n\t}\n}\n'
        )
        self.assertEqual(
            steam_libraries(root),
            [root, Path("/mnt/games/SteamLibrary"), Path("D:\\Steam Library")],
        )

    @unittest.skipUnless(sys.platform.startswith("linux"), "Linux folder layout")
    def test_finds_steam_and_openmw_installs(self):
        steam = make_install(self.home / ".local/share/Steam/steamapps/common/Morrowind/Data Files")
        other = make_install(self.home / "games" / "Morrowind" / "Data Files")
        cfg = self.home / ".config" / "openmw" / "openmw.cfg"
        cfg.parent.mkdir(parents=True)
        cfg.write_text(f'data="{other}"\ndata="{self.home / "mods"}"\ncontent=Mod.esp\n')
        with mock.patch.dict("os.environ", {"XDG_CONFIG_HOME": str(self.home / ".config")}):
            found = find_installs(self.home)
            self.assertEqual(found, [("Steam", steam), ("openmw.cfg", other)])
            self.assertEqual(data_files(None, self.home), (steam, "Steam"))

    @unittest.skipUnless(sys.platform.startswith("linux"), "Linux folder layout")
    def test_nothing_found(self):
        with mock.patch.dict("os.environ", {"XDG_CONFIG_HOME": str(self.home / ".config")}):
            with self.assertRaisesRegex(InstallError, "can't find Morrowind"):
                data_files(None, self.home)


class ProfileTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self._tmp.name)
        self.base = make_install(
            self.dir / "Data Files",
            "Tribunal.esm",
            "Morrowind.bsa",
            "Tribunal.bsa",
            "Unofficial.bsa",
            "SomeMod.esp",
        )

    def tearDown(self):
        self._tmp.cleanup()

    def test_vanilla_is_official_files_only(self):
        r = resolve(load_profile(None), self.base)
        self.assertEqual([p.name for p in r.content], ["Morrowind.esm", "Tribunal.esm"])
        # Other archives and plugins in Data Files are left out.
        self.assertEqual([p.name for p in r.archives], ["Morrowind.bsa", "Tribunal.bsa"])
        self.assertEqual(r.data_dirs, [self.base])
        self.assertTrue(r.profile.is_vanilla)

    def test_parse(self):
        p = parse_profile(
            '# comment\ndata="/mods/Rock && Roll"\nfallback-archive=Rock.bsa\ncontent=Rock.esp\n',
            "rock",
        )
        self.assertEqual(p.data, [Path("/mods/Rock & Roll")])
        self.assertEqual((p.archives, p.content), (["Rock.bsa"], ["Rock.esp"]))
        self.assertFalse(p.is_vanilla)

    def test_parse_errors(self):
        for text, message in [
            ("content=*.esp", "no wildcards"),
            ("data-local=/x", "unknown setting"),
            ("content=Tribunal.esm", "official content"),
            ("just words", "expected key=value"),
            ("content=", "needs a value"),
        ]:
            with self.subTest(text=text), self.assertRaisesRegex(ProfileError, message):
                parse_profile(text, "bad")

    def test_extras_follow_official_files_and_later_folders_win(self):
        mods = self.dir / "mods"
        mods.mkdir()
        (mods / "SomeMod.esp").write_bytes(b"newer")
        (mods / "Extra.bsa").write_bytes(b"")
        profile = Profile("mine", data=[mods], archives=["Extra.bsa"], content=["somemod.esp"])
        r = resolve(profile, self.base)
        self.assertEqual(r.content[-1], mods / "SomeMod.esp")
        self.assertEqual([p.name for p in r.archives][-1], "Extra.bsa")
        self.assertEqual(r.data_dirs, [self.base, mods])
        self.assertIn("+ 3 extra files", r.summary()[0])

    def test_missing_files_and_folders(self):
        with self.assertRaisesRegex(ProfileError, "can't find Nope.esp"):
            resolve(Profile("x", content=["Nope.esp"]), self.base)
        with self.assertRaisesRegex(ProfileError, "doesn't exist"):
            resolve(Profile("x", data=[self.dir / "gone"]), self.base)


class CommandTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self._tmp.name)
        self.base = make_install(self.dir / "Data Files")
        (self.base / "meshes").mkdir()
        (self.base / "meshes" / "barrel.nif").write_bytes(barrel())
        self.profiles = self.dir / "profiles"
        patches = [
            mock.patch.object(profiles, "profiles_dir", lambda: self.profiles),
            mock.patch.object(guarconv, "profiles_dir", lambda: self.profiles),
        ]
        for p in patches:
            p.start()
            self.addCleanup(p.stop)

    def tearDown(self):
        self._tmp.cleanup()

    def run_main(self, *argv):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            status = guarconv.main(list(argv))
        return status, out.getvalue() + err.getvalue()

    def test_new_list_show(self):
        status, text = self.run_main("profile", "new", "mine")
        self.assertEqual(status, 0)
        path = self.profiles / "mine.cfg"
        self.assertTrue(path.is_file())
        self.assertEqual(load_profile("mine").name, "mine")  # the template has no files yet
        self.assertEqual(self.run_main("profile", "new", "mine")[0], 1)  # already exists

        status, text = self.run_main("profile", "list")
        self.assertIn("vanilla", text)
        self.assertIn("mine", text)

        status, text = self.run_main("profile", "show", "--data", str(self.base))
        self.assertEqual(status, 0)
        self.assertIn("Profile vanilla: official content (Morrowind.esm)", text)

    def test_non_vanilla_build_asks_first(self):
        (self.profiles).mkdir()
        (self.base / "Mod.esp").write_bytes(b"")
        (self.profiles / "mods.cfg").write_text("content=Mod.esp\n")
        out = self.dir / "out"
        args = ["mesh", "convert", "--data", str(self.base), "barrel.nif", "--out", str(out)]
        # Tests run without a terminal, so it can't ask: it stops instead.
        status, text = self.run_main(*args, "--profile", "mods")
        self.assertEqual(status, 1)
        self.assertIn("Profile mods: official content (Morrowind.esm) + 1 extra file", text)
        self.assertIn("add --yes", text)
        self.assertFalse(out.exists())
        # (The status is 1 either way: the test barrel's texture is missing.)
        status, text = self.run_main(*args, "--profile", "mods", "--yes")
        self.assertIn("wrote 1 models", text)
        # Vanilla never asks.
        status, text = self.run_main(*args)
        self.assertNotIn("Profile", text)
        self.assertIn("wrote 1 models", text)

    def test_unknown_profile(self):
        status, text = self.run_main("profile", "show", "nope", "--data", str(self.base))
        self.assertEqual(status, 1)
        self.assertIn("guarconv profile new nope", text)


if __name__ == "__main__":
    unittest.main()

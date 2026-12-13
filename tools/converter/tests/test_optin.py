"""Tests for optin.py: the recommended set, downloaded from a stand-in for
GitHub (no network)."""

import argparse
import contextlib
import io
import json
import sys
import tempfile
import unittest
import urllib.parse
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import guarconv  # noqa: E402
import optin  # noqa: E402
from profiles import parse_profile  # noqa: E402


class FakeGitHub:
    """Serves each source's file list and files, counting what's fetched."""

    def __init__(self, files_by_repo: dict[str, dict[str, bytes]]):
        self.files = files_by_repo
        self.fetched: list[str] = []
        self.damaged: set[str] = set()  # paths served with a byte changed

    def __call__(self, url: str) -> bytes:
        self.fetched.append(url)
        for source in optin.RECOMMENDED:
            files = self.files.get(source.repo, {})
            tree_url = f"{optin.API}/repos/{source.repo}/git/trees/{source.commit}?recursive=1"
            if url == tree_url:
                tree = [
                    {"path": p, "type": "blob", "sha": optin.blob_hash(d), "size": len(d)}
                    for p, d in files.items()
                ]
                tree.append({"path": "00 Core", "type": "tree", "sha": "0" * 40})
                return json.dumps({"tree": tree, "truncated": False}).encode()
            raw = f"{optin.RAW}/{source.repo}/{source.commit}/"
            if url.startswith(raw):
                path = urllib.parse.unquote(url[len(raw) :])
                data = files[path]
                return data[:-1] + b"?" if path in self.damaged else data
        raise optin.OptInError(f"no such url: {url}")


def sample_files():
    mop, atlas = optin.RECOMMENDED
    return {
        mop.repo: {
            "00 Core/meshes/f/flora_tree_wg_01.nif": b"tree" * 100,
            "00 Core/meshes/l/light_de_streetlight_01.nif": b"lamp" * 50,
            "02 Weapon Sheathing Patch/meshes/w/sheath.nif": b"not wanted",
            "Contributors.txt": b"names",
        },
        atlas.repo: {
            "00 Core/Meshes/d/ex_colony_door04.nif": b"door" * 30,
            "01 Textures - Vanilla/Textures/atl/atlas_01.dds": b"atlas" * 40,
            "01 Textures - MET/Textures/atl/atlas_01.dds": b"other textures",
        },
    }


class DownloadTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.github = FakeGitHub(sample_files())
        self.quiet = lambda _line: None

    def tearDown(self):
        self._tmp.cleanup()

    def test_only_the_folders_guar_uses(self):
        mop = optin.RECOMMENDED[0]
        target = optin.download(mop, self.root / "mods", self.github, self.quiet)
        self.assertEqual(target.name, f"morrowind-optimization-patch-{mop.commit[:7]}")
        got = sorted(p.relative_to(target).as_posix() for p in target.rglob("*") if p.is_file())
        self.assertEqual(
            got,
            [
                ".guar-complete",
                "00 Core/meshes/f/flora_tree_wg_01.nif",
                "00 Core/meshes/l/light_de_streetlight_01.nif",
            ],
        )
        self.assertEqual(
            (target / "00 Core/meshes/f/flora_tree_wg_01.nif").read_bytes(), b"tree" * 100
        )

    def test_a_finished_download_isnt_fetched_again(self):
        mop = optin.RECOMMENDED[0]
        optin.download(mop, self.root, self.github, self.quiet)
        self.github.fetched.clear()
        optin.download(mop, self.root, self.github, self.quiet)
        self.assertEqual(self.github.fetched, [])

    def test_an_interrupted_one_goes_on_where_it_stopped(self):
        mop = optin.RECOMMENDED[0]
        target = optin.download(mop, self.root, self.github, self.quiet)
        (target / optin.COMPLETE).unlink()  # as if it had stopped before the end
        (target / "00 Core/meshes/l/light_de_streetlight_01.nif").unlink()
        self.github.fetched.clear()
        optin.download(mop, self.root, self.github, self.quiet)
        raw = [u for u in self.github.fetched if u.startswith(optin.RAW)]
        self.assertEqual(len(raw), 1)
        self.assertTrue(raw[0].endswith("light_de_streetlight_01.nif"))
        self.assertIn("%20", raw[0])  # "00 Core", quoted

    def test_a_damaged_file_stops_it_and_isnt_kept(self):
        mop = optin.RECOMMENDED[0]
        self.github.damaged.add("00 Core/meshes/f/flora_tree_wg_01.nif")
        with self.assertRaises(optin.OptInError):
            optin.download(mop, self.root, self.github, self.quiet)
        target = self.root / f"morrowind-optimization-patch-{mop.commit[:7]}"
        self.assertFalse((target / "00 Core/meshes/f/flora_tree_wg_01.nif").exists())
        self.assertFalse((target / optin.COMPLETE).exists())

    def test_a_cut_short_file_list_is_refused(self):
        def truncated(url):
            return json.dumps({"tree": [], "truncated": True}).encode()

        with self.assertRaises(optin.OptInError):
            optin.download(optin.RECOMMENDED[0], self.root, truncated, self.quiet)

    def test_the_profile_names_the_folders_in_load_order(self):
        path = optin.ensure_recommended(
            self.github, self.quiet, self.root / "mods", self.root / "profiles"
        )
        self.assertEqual(path.name, "recommended.cfg")
        profile = parse_profile(path.read_text(encoding="utf-8"), "recommended", path)
        mop, atlas = optin.RECOMMENDED
        self.assertEqual(
            [p.relative_to(self.root / "mods").as_posix() for p in profile.data],
            [
                f"morrowind-optimization-patch-{mop.commit[:7]}/00 Core",
                f"project-atlas-{atlas.commit[:7]}/00 Core",
                f"project-atlas-{atlas.commit[:7]}/01 Textures - Vanilla",
            ],
        )

    def test_paths_with_quotes_and_ampersands_read_back(self):
        odd = '/home/Tom & "Jerry"/mods/00 Core'
        text = optin.profile_text([Path(odd)])
        self.assertEqual(parse_profile(text, "recommended").data, [Path(odd)])


class NetworkTest(unittest.TestCase):
    def test_the_ssl_context_loads(self):
        import ssl

        self.assertIsInstance(optin.ssl_context(), ssl.SSLContext)


class InstallQuestionTest(unittest.TestCase):
    def args(self, **kw):
        base = {"profile": None, "recommended": False, "yes": False}
        base.update(kw)
        return argparse.Namespace(**base)

    def choose(self, args, interactive, answer="", ensure=None):
        ensure = ensure or mock.Mock(return_value=Path("/settings/profiles/recommended.cfg"))
        out = io.StringIO()
        with (
            mock.patch.object(optin, "ensure_recommended", ensure),
            mock.patch("builtins.input", return_value=answer),
            contextlib.redirect_stdout(out),
        ):
            result = guarconv._recommended_profile(args, interactive)
        return result, ensure, out.getvalue()

    def test_enter_says_yes(self):
        (profile, asked), ensure, _ = self.choose(self.args(), True, "")
        self.assertEqual((profile, asked), (str(Path("/settings/profiles/recommended.cfg")), True))
        ensure.assert_called_once()

    def test_no_keeps_the_game_alone(self):
        (profile, asked), ensure, _ = self.choose(self.args(), True, "n")
        self.assertEqual((profile, asked), (None, False))
        ensure.assert_not_called()

    def test_without_someone_to_ask_only_on_purpose(self):
        (profile, _asked), ensure, _ = self.choose(self.args(), False)
        self.assertIsNone(profile)  # scripts and --yes: vanilla, as the content policy says
        ensure.assert_not_called()
        (profile, asked), ensure, _ = self.choose(self.args(recommended=True), False)
        self.assertTrue(asked)
        ensure.assert_called_once()

    def test_a_named_profile_isnt_asked_about(self):
        (profile, asked), ensure, _ = self.choose(self.args(profile="my-mods"), True, "")
        self.assertEqual((profile, asked), ("my-mods", False))
        ensure.assert_not_called()

    def test_a_failed_download_goes_on_with_the_game(self):
        failing = mock.Mock(side_effect=optin.OptInError("no network"))
        (profile, asked), _, out = self.choose(self.args(), True, "y", failing)
        self.assertEqual((profile, asked), (None, False))
        self.assertIn("going on without them", out)


class FallbackTest(unittest.TestCase):
    """A build with the recommended mods that fails falls back to the game
    alone; any other profile's failure stays a failure (rule 6)."""

    def run_install_pack(self, results, recommended):
        built = []

        def fake_build(resolved, out, models, max_size):
            built.append(resolved.profile.name)
            result = results[len(built) - 1]
            if isinstance(result, Exception):
                raise result
            return result

        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp) / "Data Files"
            base.mkdir()
            mods = Path(tmp) / "mods"
            mods.mkdir()
            from profiles import Profile, Resolved

            resolved = Resolved(Profile("recommended", data=[mods]), base, [base, mods], [], [])
            out = io.StringIO()
            with (
                mock.patch.object(guarconv, "build_pack", fake_build),
                mock.patch.object(guarconv, "resolve", lambda p, b: Resolved(p, b, [b], [], [])),
                contextlib.redirect_stdout(out),
            ):
                status, what = guarconv._install_pack(resolved, Path(tmp) / "guar.pak", recommended)
        return status, what.profile.name, built, out.getvalue()

    def test_a_failed_build_with_the_mods_builds_the_game_alone(self):
        status, what, built, out = self.run_install_pack([1, 0], True)
        self.assertEqual((status, what, built), (0, "vanilla", ["recommended", "vanilla"]))
        self.assertIn("building the game alone instead", out)

    def test_a_crash_with_the_mods_too(self):
        status, what, built, out = self.run_install_pack([ValueError("bad nif"), 0], True)
        self.assertEqual((status, what), (0, "vanilla"))
        self.assertIn("bad nif", out)

    def test_a_good_build_is_kept(self):
        status, what, built, _ = self.run_install_pack([0], True)
        self.assertEqual((status, what, built), (0, "recommended", ["recommended"]))

    def test_other_profiles_still_fail(self):
        status, _what, built, _ = self.run_install_pack([1], False)
        self.assertEqual((status, built), (1, ["recommended"]))


if __name__ == "__main__":
    unittest.main()

"""Tests for music conversion (.gmu files). ffmpeg is replaced by a small
script that prints a canned IMA ADPCM WAV, so no ffmpeg is needed."""

import contextlib
import io
import os
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import guarconv  # noqa: E402
import music  # noqa: E402
from esm import Header, write_content_file  # noqa: E402


def ima_wav(blocks=2, data_size=None, fact=True):
    """A stereo 48 kHz IMA ADPCM WAV with 1024-byte blocks, like ffmpeg's."""
    fmt = struct.pack("<HHIIHHHH", 0x11, 2, 48000, 48331, 1024, 4, 2, 1017)
    body = b"fmt " + struct.pack("<I", len(fmt)) + fmt
    if fact:
        body += b"fact" + struct.pack("<I", 4) + struct.pack("<I", blocks * 1017 - 5)
    data = bytes(range(256)) * 4 * blocks
    body += b"data" + struct.pack("<I", len(data) if data_size is None else data_size) + data
    return b"RIFF" + struct.pack("<I", 4 + len(body)) + b"WAVE" + body


class WavTest(unittest.TestCase):
    def test_parse(self):
        wav = music.parse_ima_wav(ima_wav())
        self.assertEqual((wav.channels, wav.rate, wav.block_size), (2, 48000, 1024))
        self.assertEqual(wav.block_samples, 1017)
        self.assertEqual(wav.samples, 2 * 1017 - 5)  # from the fact chunk
        self.assertEqual(len(wav.data), 2048)

    def test_sizes_missing_when_piped(self):
        data = ima_wav(data_size=0xFFFFFFFF, fact=False) + b"\x01" * 100  # and a partial block
        wav = music.parse_ima_wav(data)
        self.assertEqual(len(wav.data), 2048)  # whole blocks only
        self.assertEqual(wav.samples, 2 * 1017)

    def test_not_ima(self):
        data = bytearray(ima_wav())
        data[20] = 1  # PCM
        with self.assertRaisesRegex(music.MusicError, "IMA"):
            music.parse_ima_wav(bytes(data))

    def test_gmu_round_trip(self):
        wav = music.parse_ima_wav(ima_wav())
        back = music.read_gmu(music.write_gmu(wav))
        self.assertEqual(back, wav)
        self.assertEqual(music.GMU_HEADER.size, 32)

    def test_tracks_and_names(self):
        names = [
            "music\\explore\\mx_explore_1.mp3",
            "music\\battle\\mx_battle_2.mp3",
            "music\\readme.txt",
            "sound\\fx\\a.wav",
        ]
        self.assertEqual(
            music.tracks(names),
            [
                ("battle", "music\\battle\\mx_battle_2.mp3"),
                ("explore", "music\\explore\\mx_explore_1.mp3"),
            ],
        )
        self.assertEqual(
            music.output_name("music\\explore\\mx_explore_1.mp3"), "music/explore/mx_explore_1.gmu"
        )


class CommandTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        tmp = Path(self._tmp.name)
        self.data = tmp / "Data Files"
        (self.data / "Music" / "Explore").mkdir(parents=True)
        (self.data / "Music" / "Explore" / "mx_explore_1.mp3").write_bytes(b"not really mp3")
        (self.data / "Music" / "Battle").mkdir(parents=True)
        (self.data / "Music" / "Battle" / "mx_battle_1.mp3").write_bytes(b"not really mp3")
        write_content_file(self.data / "Morrowind.esm", Header(), [])
        self.wav = tmp / "canned.wav"
        self.wav.write_bytes(ima_wav())
        # A stand-in for ffmpeg that answers with the canned WAV. Windows
        # doesn't run scripts by their #! line, so there a batch file runs it.
        fake = (
            "import sys\nsys.stdin.buffer.read()\n"
            f"sys.stdout.buffer.write(open({str(self.wav)!r}, 'rb').read())\n"
        )
        if os.name == "nt":
            script = tmp / "fake_ffmpeg.py"
            script.write_text(fake)
            self.ffmpeg = tmp / "ffmpeg.cmd"
            self.ffmpeg.write_text(f'@"{sys.executable}" "{script}" %*\n')
        else:
            self.ffmpeg = tmp / "ffmpeg"
            self.ffmpeg.write_text(f"#!{sys.executable}\n{fake}")
            os.chmod(self.ffmpeg, 0o755)
        self.out = tmp / "out"

    def tearDown(self):
        self._tmp.cleanup()

    def run_command(self, *extra):
        report = io.StringIO()
        with contextlib.redirect_stdout(report), contextlib.redirect_stderr(report):
            status = guarconv.main(
                ["music", "build", "--data", str(self.data), "--out", str(self.out), *extra]
            )
        return status, report.getvalue()

    def test_build(self):
        status, report = self.run_command("--ffmpeg", str(self.ffmpeg))
        self.assertEqual(status, 0, report)
        self.assertIn("wrote 2 tracks (1 battle, 1 explore)", report)
        gmu = music.read_gmu((self.out / "music" / "explore" / "mx_explore_1.gmu").read_bytes())
        self.assertEqual(len(gmu.data), 2048)
        listing = (self.out / "music" / "music.txt").read_text()
        self.assertEqual(
            listing,
            "battle\tmusic/battle/mx_battle_1.gmu\t0.0\nexplore\tmusic/explore/mx_explore_1.gmu\t0.0\n",
        )

    def test_without_ffmpeg(self):
        status, report = self.run_command("--ffmpeg", str(self.out / "no-such-ffmpeg"))
        self.assertEqual(status, 1)
        self.assertIn("ffmpeg isn't installed", report)


if __name__ == "__main__":
    unittest.main()

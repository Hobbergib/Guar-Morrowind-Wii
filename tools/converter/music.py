"""Music for the Wii: the game's MP3s as IMA ADPCM (.gmu files,
docs/formats.md).

Morrowind's music is loose MP3 files in Data Files/Music: Explore (played
shuffled while exploring), Battle, and Special (title, death, level up).
The Wii shouldn't decode MP3 (several percent of its CPU), and its homebrew
sound libraries only play PCM, so the converter stores 4-bit IMA ADPCM,
which the Wii's CPU decodes for under 1% (source/audio/ima.c).

Decoding MP3 and encoding ADPCM in Python would take far too long, so
ffmpeg does both: 48 kHz stereo, Microsoft's IMA ADPCM WAV layout, 1024-byte
blocks. 48 kHz because that's the rate the Wii mixes at: its sound library
resamples other rates without interpolating, which roughens the music. The
converter checks ffmpeg's WAV and keeps the blocks in a .gmu file with a
small header. Music isn't in the pack: it's written as loose
files under music/, with a list, music/music.txt, so `pack build` doesn't
redo it and the Wii can stream it from the card.
"""

from __future__ import annotations

import shutil
import struct
import subprocess
from dataclasses import dataclass

GMU_MAGIC = b"GMUS"
GMU_VERSION = 1
# magic, version, channels, sample rate, block size, samples per block (per
# channel), block count, samples (per channel), reserved: 32 bytes.
GMU_HEADER = struct.Struct(">4sHHIIIII4x")
SAMPLE_RATE = 48000
CHANNELS = 2
BLOCK_SIZE = 1024
WAVE_FORMAT_IMA_ADPCM = 0x11

LIST_NAME = "music/music.txt"


class MusicError(Exception):
    pass


@dataclass
class ImaWav:
    channels: int
    rate: int
    block_size: int
    block_samples: int
    samples: int  # per channel, from the fact chunk, or the whole blocks
    data: bytes  # whole blocks only


def find_ffmpeg(explicit: str | None) -> str:
    path = explicit or shutil.which("ffmpeg")
    if not path or not shutil.which(path):
        raise MusicError(
            "ffmpeg isn't installed (it converts the music): sudo pacman -S ffmpeg, "
            "or give its path with --ffmpeg"
        )
    return path


def tracks(names: list[str]) -> list[tuple[str, str]]:
    """(kind, game file) for every MP3 in music\\<kind>\\, kind lowercase."""
    out = []
    for name in names:
        parts = name.split("\\")
        if len(parts) == 3 and parts[0] == "music" and parts[2].endswith(".mp3"):
            out.append((parts[1], name))
    return sorted(out)


def parse_ima_wav(data: bytes) -> ImaWav:
    """The blocks of an IMA ADPCM WAV. Sizes may be missing (ffmpeg writing
    to a pipe can't go back to fill them in), so the data runs to the end."""
    if len(data) < 12 or data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise MusicError("not a WAV file")
    fmt = None
    samples = None
    pos = 12
    while pos + 8 <= len(data):
        chunk, size = data[pos : pos + 4], struct.unpack_from("<I", data, pos + 4)[0]
        body = pos + 8
        if chunk == b"data":
            end = len(data) if size in (0, 0xFFFFFFFF) else min(len(data), body + size)
            payload = data[body:end]
            break
        if chunk == b"fmt " and size >= 20:
            fmt = struct.unpack_from("<HHIIHHHH", data, body)
        elif chunk == b"fact" and size >= 4:
            samples = struct.unpack_from("<I", data, body)[0]
        pos = body + size + (size & 1)
    else:
        raise MusicError("no data chunk")
    if fmt is None or fmt[0] != WAVE_FORMAT_IMA_ADPCM or fmt[5] != 4:
        raise MusicError("not 4-bit IMA ADPCM")
    tag, channels, rate, _bytes_per_second, block_size, _bits, _extra, block_samples = fmt
    whole = len(payload) // block_size * block_size
    blocks = whole // block_size
    if not samples or samples > blocks * block_samples:
        samples = blocks * block_samples
    return ImaWav(channels, rate, block_size, block_samples, samples, payload[:whole])


def encode(mp3: bytes, ffmpeg: str) -> ImaWav:
    """One MP3 as IMA ADPCM, by ffmpeg."""
    result = subprocess.run(
        [
            ffmpeg,
            "-v",
            "error",
            "-i",
            "pipe:0",
            "-ac",
            str(CHANNELS),
            "-ar",
            str(SAMPLE_RATE),
            "-c:a",
            "adpcm_ima_wav",
            "-block_size",
            str(BLOCK_SIZE),
            "-f",
            "wav",
            "pipe:1",
        ],
        input=mp3,
        capture_output=True,
        check=False,
    )
    if result.returncode != 0:
        message = result.stderr.decode("utf-8", "replace").strip().splitlines()
        raise MusicError(f"ffmpeg failed: {message[-1] if message else result.returncode}")
    wav = parse_ima_wav(result.stdout)
    if (wav.channels, wav.rate, wav.block_size) != (CHANNELS, SAMPLE_RATE, BLOCK_SIZE):
        raise MusicError(
            f"ffmpeg made {wav.channels} channels at {wav.rate} Hz in {wav.block_size}-byte blocks"
        )
    return wav


def write_gmu(wav: ImaWav) -> bytes:
    head = GMU_HEADER.pack(
        GMU_MAGIC,
        GMU_VERSION,
        wav.channels,
        wav.rate,
        wav.block_size,
        wav.block_samples,
        len(wav.data) // wav.block_size,
        wav.samples,
    )
    return head + wav.data


def read_gmu(data: bytes) -> ImaWav:
    f = GMU_HEADER.unpack_from(data)
    if f[0] != GMU_MAGIC:
        raise MusicError("not a .gmu file")
    _, _version, channels, rate, block_size, block_samples, blocks, samples = f
    body = data[GMU_HEADER.size : GMU_HEADER.size + blocks * block_size]
    return ImaWav(channels, rate, block_size, block_samples, samples, body)


def output_name(game_file: str) -> str:
    """music\\explore\\mx_explore_1.mp3 -> music/explore/mx_explore_1.gmu"""
    return game_file.replace("\\", "/").rsplit(".", 1)[0] + ".gmu"


def music_list(written: list[tuple[str, str, float]]) -> str:
    """music/music.txt: one track per line: kind, a tab, the .gmu path, a
    tab, its length in seconds."""
    return "".join(f"{kind}\t{path}\t{seconds:.1f}\n" for kind, path, seconds in sorted(written))

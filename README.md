# Guar

An in-development engine for playing *The Elder Scrolls III: Morrowind* on the Nintendo Wii, using your own copy of the game data.

**Status: pre-alpha.** The current build is a video and input test: it renders a 2D scene with GX and responds to GameCube controllers, Wii Remotes (with pointer), Nunchuks, and Classic Controllers.

Guar is not affiliated with or endorsed by Bethesda Softworks. It contains no game assets. You need a legitimate copy of Morrowind to use it.

## How it works

Guar is split into two halves:

- **The converter** (`tools/converter/`, Python) runs on your PC. It reads the original Morrowind data files and bakes them into compact, Wii-native formats: big-endian, textures in CMPR, meshes as GX display lists, audio as DSP ADPCM, and cells packed to fit fixed memory budgets.
- **The engine** (`source/`, C with devkitPPC and libogc) runs on the Wii. It only loads pre-baked data, so it stays small and predictable.

See [`docs/architecture.md`](docs/architecture.md) for the design and roadmap.

## Repository layout

```
source/            engine code (Wii)
  core/            memory arenas, utilities
  gfx/             video setup, GX, 2D drawing
  input/           controller support and action mapping
include/           engine headers, mirroring source/
data/              small files embedded into the binary
hbc/               Homebrew Channel metadata (meta.xml, icon.png)
tools/converter/   PC-side data converter (Python)
docs/              design notes
```

## Building the engine

1. Install [devkitPro](https://devkitpro.org/wiki/Getting_Started) with the Wii tools (`wii-dev` group).
2. Make sure `DEVKITPRO` and `DEVKITPPC` are set in your environment.
3. From the repository root:

```sh
make            # builds guar.dol
make dolphin    # builds and launches in Dolphin
make run        # builds and sends to the Homebrew Channel via wiiload
make package    # builds dist/apps/guar/ for your SD card
```

## Running

- **Dolphin:** `make dolphin`, or open `guar.dol` in Dolphin directly. Configure emulated controllers to test each input type.
- **Wii over Wi-Fi:** open the Homebrew Channel, then `make run` (set `WIILOAD=tcp:<wii-ip>` first).
- **Wii from SD:** `make package`, then copy `dist/apps/guar/` to `apps/guar/` on your SD card.

Exit with HOME on a Wii Remote or Classic Controller, or Start+Z on a GameCube controller.

## Using the converter

Requires Python 3.9 or newer, with no extra packages yet.

```sh
python tools/converter/guarconv.py bsa stats   /path/to/Morrowind/Data\ Files/Morrowind.bsa
python tools/converter/guarconv.py bsa list    /path/to/Morrowind.bsa --ext .nif
python tools/converter/guarconv.py bsa extract /path/to/Morrowind.bsa "meshes\\x\\example.nif" out.nif
python tools/converter/tests/test_bsa.py
```

Keep your game data outside the repository, or in `gamedata/`, which is gitignored.

## License

TBD. If code from OpenMW (GPL-3.0) is ever copied into this project, the project must be GPL-3.0 as well.

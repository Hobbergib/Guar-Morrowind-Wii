# Guar

An in-development engine for playing *The Elder Scrolls III: Morrowind* on the Nintendo Wii, using your own copy of the game data.

**Status: pre-alpha.** The current build is a video and input test. It renders a 2D scene with GX and responds to GameCube controllers, Wii Remotes (pointer and swings), Nunchuks, and Classic Controllers.

Goals:

- **Plugin support.** Use your load order of `.esp`/`.esm` files and mod assets. Plugins are merged by the converter on your PC.
- **Wii Remote motion controls.**
  - The pointer drives the cursor and looks around.
  - Swings become Morrowind's slash, chop, and thrust attacks.
- **GameCube controller** and Classic Controller support, with button attacks that work the way they do in Morrowind.

Guar is not affiliated with or endorsed by Bethesda Softworks. It contains no game assets. You need a legitimate copy of Morrowind to use it.

## How it works

Guar is split into two halves:

- **The converter** (`tools/converter/`, Python) runs on your PC. It reads the original Morrowind data files and bakes them into compact, Wii-native formats: big-endian, textures in CMPR, meshes as GX display lists, audio as DSP ADPCM, and cells packed to fit fixed memory budgets.
- **The engine** (`source/`, C with devkitPPC and libogc) runs on the Wii. It only loads pre-baked data, so it stays small and predictable.

Plugins are handled by the converter: it applies your load order (with the same override rules as Morrowind and OpenMW) and bakes the merged result. Change your load order, re-run the converter.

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
tests/host/        PC-side unit tests for engine code (C)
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

What to try in the test scene:

| Input | GameCube | Wii Remote (+ Nunchuk) | Classic |
|---|---|---|---|
| Move the square | Control stick | Nunchuk stick | Left stick |
| Look (bottom-right box) | C-stick | Point toward the screen edges | Right stick |
| Attack | Hold and release R | Swing the remote, or hold and release B | Hold and release R |
| Cursor | | Point at the screen | |

Swing side to side for a slash (wide bar), up and down for a chop (tall bar), or push forward for a thrust (square). Harder swings draw bigger and brighter. For button attacks, the direction you're moving picks the attack, like in Morrowind.

In Dolphin, map the emulated Wii Remote's Motion Simulation > Swing to keys to test swings without hardware.

## Using the converter

Requires Python 3.9 or newer, with no extra packages yet.

```sh
# Archives
python tools/converter/guarconv.py bsa stats   /path/to/Morrowind/Data\ Files/Morrowind.bsa
python tools/converter/guarconv.py bsa list    /path/to/Morrowind.bsa --ext .nif
python tools/converter/guarconv.py bsa extract /path/to/Morrowind.bsa "meshes\\x\\example.nif" out.nif

# Content files and load order
python tools/converter/guarconv.py esm info /path/to/Data\ Files/SomeMod.esp
python tools/converter/guarconv.py plugins merge --data /path/to/Data\ Files \
    Morrowind.esm Tribunal.esm Bloodmoon.esm SomeMod.esp
python tools/converter/guarconv.py plugins merge --openmw-cfg ~/.config/openmw/openmw.cfg
python tools/converter/guarconv.py plugins merge --openmw-cfg openmw.cfg --out merged.esp

# Which mod provides an asset
python tools/converter/guarconv.py data which --openmw-cfg openmw.cfg "textures\\tx_rock_01.dds"
```

`plugins merge` reports what each file adds, changes, and deletes, and lists records that several plugins change (where load order matters). `--out` writes the merged result as one `.esp` for checking in OpenMW-CS.

## Tests

```sh
python -m unittest discover -s tools/converter/tests   # converter
make -C tests/host                                     # engine code that runs on a PC (any C compiler)
```

GitHub Actions runs both and builds `guar.dol` on every push. The Homebrew Channel package is attached to each run as an artifact.

Keep your game data outside the repository, or in `gamedata/`, which is gitignored.

## License

TBD. If code from OpenMW (GPL-3.0) is ever copied into this project, the project must be GPL-3.0 as well.

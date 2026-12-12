# Guar 🦖

A Wii engine for *The Elder Scrolls III: Morrowind*, running your own copy of the game. A converter on your PC turns the game's files into Wii formats; the Wii streams the world from an SD card or USB drive.

**Pre-alpha: a world to walk, not yet a game.**

| Works | Not yet |
|---|---|
| The whole map: a 3×3 of exterior cells streams around you, the cells ahead load early; interiors | People and creatures |
| Models, land, lights, fog, the exploration music | Water, sky, weather, effects |
| Walking, jumping, stairs and slopes: OpenMW's movement code, ported | Items, combat, magic |
| Doors: to other cells, swinging, locked | Dialogue, quests, scripts |
| 60 fps in Vivec and Raven Rock, an even 30 where it can't keep up | Inventory, map and journal; saving |
| GameCube controller, Wii Remote and Nunchuk, Classic Controller | |
| The game's own font; an Options menu with every setting | |

Behavior follows [OpenMW](https://openmw.org) where it differs from the original game.

## Playing

You need a Wii with the Homebrew Channel, a FAT32 SD card or USB drive with 1 GB free, and Morrowind installed on a PC. There's no public release yet; [docs/install.md](docs/install.md) is the guide for when there is (run `guar-setup`, choose the card). Until then, build it as below.

## Building

On Arch or CachyOS, with devkitPro's `wii-dev` ([setup](docs/development.md#setup)):

```sh
make doctor                                   # what's missing, and how to get it
make                                          # guar.dol
make test                                     # converter and engine tests, on the PC
python3 tools/converter/guarconv.py install   # Guar and your converted game onto an SD card
```

- **Converter** (`tools/converter/`, Python, standard library only): reads the ESM, BSA, NIF and DDS files, merges the load order (official files only, unless a profile adds mods), and writes one pack of display lists, CMPR textures, collision trees and cells, each checked against the Wii's memory budgets.
- **Engine** (`source/`, C with devkitPPC and libogc): loads the pack into fixed memory pools and draws with GX.

[development.md](docs/development.md): setup, Dolphin, the debug console, the converter's commands · [testing.md](docs/testing.md) · [architecture.md](docs/architecture.md) · [roadmap.md](docs/roadmap.md) · [status.md](docs/status.md) · [soul.md](docs/soul.md) · [CONTRIBUTING.md](CONTRIBUTING.md)

## License

GPL-3.0-only, like OpenMW, apart from the Homebrew Channel icon (`hbc/icon.png`), which shows the game. Guar contains none of the game's files and isn't affiliated with Bethesda Softworks; you need your own copy of Morrowind.

## AI disclosure

Guar is made with heavy use of AI. Nearly all of its code, tests and documentation are written by Claude Code, Anthropic's AI coding tool, following the maintainer's direction and the project's rules ([CLAUDE.md](CLAUDE.md), [docs/soul.md](docs/soul.md)). The maintainer decides what to build and how it should behave, and tests it on a real Wii; automated tests and scripted runs in Dolphin check the rest.

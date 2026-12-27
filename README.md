# Guar: Morrowind on the Wii

Guar is a homebrew engine that plays *The Elder Scrolls III: Morrowind* on the Nintendo Wii, from your own copy of the game. A converter on your PC turns the game's files into Wii formats; the Wii streams the world from an SD card or USB drive.

**Pre-alpha: a world to walk, not yet a game.**

<p align="center">
  <img src="docs/images/seyda-neen.png" alt="Seyda Neen: Fargoth, and an Imperial guard on patrol" width="32%">
  <img src="docs/images/balmora.png" alt="Balmora's market square, a Hlaalu guard walking across it" width="32%">
  <img src="docs/images/ald-ruhn.png" alt="Ald-ruhn: a Redoran guard on the steps up to Skar" width="32%">
  <br>
  <img src="docs/images/vivec.png" alt="Vivec: an Ordinator coming off a bridge, a canton in the mist" width="32%">
  <img src="docs/images/sadrith-mora.png" alt="Sadrith Mora's market, a Telvanni guard passing a trader" width="32%">
  <img src="docs/images/skaal-village.png" alt="Skaal Village in the snow, Hagrad the Stone in his furs" width="32%">
  <br>
  <img src="docs/images/netches.png" alt="A netch herder under her herd" width="32%">
  <img src="docs/images/guar.png" alt="A pack guar at the Ahemmusa camp" width="32%">
  <img src="docs/images/mournhold.png" alt="Mournhold's throne room and the king's bodyguard" width="32%">
</p>
<p align="center"><sub>Seyda Neen, Balmora and Ald-ruhn; Vivec, Sadrith Mora and Skaal Village; a netch herder and her herd, a pack guar at an Ashlander camp, and Mournhold's throne room. Drawn by Guar in Dolphin, at the Wii's own resolution, from the maintainer's own copy of the game with the recommended mods.</sub></p>

| Works | Not yet |
|---|---|
| The whole map: a 3×3 of exterior cells streams around you, the cells ahead load early; interiors | Voices |
| People and creatures, walking, swimming and flying about as OpenMW's do; those with somewhere to go go there, and who follows you comes along, through doors too; those you come up to turn to you; the dead lying dead | People and creatures fighting |
| Talking to people: greetings, topics, choices, and what comes of them (quests move on, things change hands), every line chosen by OpenMW's rules; the journal | Quests from start to end; persuasion, trading and other services |
| Models, land, lights, fog, the exploration music | Water, sky, weather, effects |
| Models that move by themselves: banners in the wind, spouts, machinery | Sound effects |
| Walking, jumping, stairs and slopes: OpenMW's movement code, ported | Items, combat, magic |
| Doors: to other cells, swinging, locked | Most of the game's script functions |
| Scripts: every object's and the global ones run each frame, with OpenMW's compiler; the first of the game's functions (moving objects, message boxes, game time, what people do and say, quests) | Inventory and map; saving |
| A console that runs MWScript (`coc`, `coe`, ...), with an on-screen keyboard for controllers | |
| 60 fps in Vivec and Raven Rock, an even 30 where it can't keep up | |
| GameCube controller, Wii Remote and Nunchuk, Classic Controller | |
| The game's own font; an Options menu with every setting | |
| Optional mods that lighten the models (the Morrowind Optimization Patch and Project Atlas), offered by the setup program | |

Tested in Dolphin with the real game: every exterior cell and all but three interiors (the three OpenMW's own rules also leave with nothing to stand on) put you on your feet, and the towns can be walked through.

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

GPL-3.0-only, like OpenMW, apart from Bullet's contact code (`third_party/bullet/`, zlib license), the Homebrew Channel icon (`hbc/icon.png`) and the screenshots of the game in `docs/images/` (`seyda-neen.png`, `balmora.png`, `ald-ruhn.png`, `vivec.png`, `sadrith-mora.png`, `skaal-village.png`, `netches.png`, `guar.png`, `mournhold.png`), which show the game. Guar contains none of the game's files and isn't affiliated with Bethesda Softworks; you need your own copy of Morrowind.

## AI disclosure

Guar is made with heavy use of AI. Nearly all of its code, tests and documentation are written by Claude Code, Anthropic's AI coding tool, following the maintainer's direction and the project's rules ([CLAUDE.md](CLAUDE.md), [docs/soul.md](docs/soul.md)). The maintainer decides what to build and how it should behave, and tests it on a real Wii; automated tests and scripted runs in Dolphin check the rest.

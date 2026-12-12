# Guar: project soul

This file is the context and intent behind the project. Read it before making design decisions. When code and this document disagree, ask rather than guess.

## What this is

Guar is a homebrew engine for playing *The Elder Scrolls III: Morrowind* on the Nintendo Wii, using the player's own copy of the game data. It is **not** a port of OpenMW or of the original executable. It's a new, lean engine written for exactly one piece of hardware.

A solo hobby project, built with AI assistance. Scope honestly: a "walk around Vvardenfell on a Wii" tech demo is the first real goal. A complete, beatable game is a multi-year stretch goal. Prefer cutting scope over cutting quality.

## Why not port something existing

- **Original Morrowind (PC or Xbox):** closed-source x86 binaries on DirectX. The Wii is PowerPC. Emulation is not viable.
- **OpenMW:** built for modern PCs. It uses hundreds of MB to GBs of RAM (OpenSceneGraph, Bullet, navmesh generation, Lua), needs OpenGL with shaders (the Wii has no OpenGL and no programmable shaders), is multithreaded (the Wii has one core), and its loaders would need a full endianness audit.
- **The model to follow is CavEX**, which reimplemented Minecraft Beta for the Wii in C rather than porting Java. Guar does the same for Morrowind's data.

OpenMW is still the best *reference* for file formats, mechanics, and techniques. Guar is licensed GPL-3.0-only, like OpenMW, so its code may be adapted here. Note the OpenMW file and commit it came from, and remember its runtime designs assume a modern PC.

## Target hardware

| | Wii |
|---|---|
| CPU | 729 MHz Broadway (PowerPC, big-endian, single core) |
| RAM | 88 MB total: 24 MB fast MEM1 (1T-SRAM) + 64 MB MEM2 (GDDR3) |
| GPU | Hollywood (upgraded GameCube Flipper), fixed-function TEV pipeline, 16 TEV stages, 8 hardware lights |
| Output | 640×480 (480i/480p), optional anamorphic 16:9; PAL may use 528 lines |
| Storage | SD/USB via homebrew; no hard drive |

For comparison, the original Xbox (733 MHz Pentium III, 64 MB unified RAM, 8 GB hard drive) ran Morrowind only with heroic effort. Vanilla content fitting in 64 MB proves it can fit in 88 MB with discipline. It does not prove there is headroom.

## Core principles

1. **Do the hard work offline.** The PC-side converter handles everything computable ahead of time: endian swapping, texture conversion, scene-graph flattening, mesh quantization, collision simplification, distant-land generation, audio conversion, MWScript compilation, font baking. The Wii only loads blobs and draws them.
2. **Fixed budgets, enforced at build time.** Every cell has a memory slot. The converter measures each cell and warns when one exceeds its budget. Memory problems should surface in the converter, never at hour six of a playthrough.
3. **No fragmentation, ever.** This is the main lesson from the Xbox version. Bethesda had the game silently **reboot the Xbox during loading screens** to recover memory. The real problem was heap fragmentation over long sessions. Guar prevents it by design: streamed content lives in arenas (linear allocators) that are reset whole. The general heap is only for long-lived allocations at startup.
4. **One target, no abstraction layers.** Write straight to GX. One resolution, one memory layout. Don't build portability the Wii doesn't need.
5. **Bring your own data.** The engine and converter ship with zero Bethesda assets. The converter reads the user's own install (and optionally their own Xbox disc image). Never commit game data. Keep "Morrowind" and "Elder Scrolls" out of project names; use them only descriptively.

## Architecture

### Converter (`tools/converter/`, Python)

Reads BSA/ESM/ESP/NIF/DDS/MP3 and emits Wii-native formats:

- Textures → **CMPR** (nearly identical to DXT1, which most Morrowind textures already use), with pre-generated mipmaps and a size cap. I4/I8 for grayscale masks, IA4/IA8 for fonts and UI glyphs, palette formats where colors are few.
- Meshes → flattened, quantized GX display lists. Morrowind NIFs have deep, redundant node hierarchies; collapse transforms and merge geometry sharing materials, as OpenMW's scene optimizer does. Use compact vertex formats (16-bit fixed-point positions, 8-bit normals).
- Skinned meshes → split into batches of at most 10 bones for GX matrix-palette skinning.
- Collision → simplified separately from render meshes. Most visible geometry doesn't need to be collidable.
- Distant land → pre-generated crude LOD meshes and merged distant statics (see MGE XE's distant land and OpenMW's object paging).
- Audio (music and voice MP3s) → **DSP ADPCM**, decoded free by the audio DSP. Don't decode MP3 on the CPU.
- MWScript → compiled offline to bytecode; the Wii runs an interpreter.
- Books and scrolls → the HTML-like markup simplified offline so the Wii only handles line breaks, fonts, and images.
- Fonts → the game's own bitmap fonts, as OpenMW uses them, converted into IA4 atlases with a glyph metrics table. OpenMW's openly licensed Morrowind-style font, MysticCards (it replaced Pelagiad), is the fallback for installs without them.
- UI layouts → authored as text on PC, baked to compact binaries.

What exists so far:

- The BSA reader (`bsa.py`, v0x100 Morrowind format).
- The ESM/ESP reader and load-order merge (`esm.py`, `loadorder.py`). Plugins, including extra masters, are merged offline with the original engine's override rules.
- The asset lookup across data folders and archives (`vfs.py`).

Their tests only prove the readers agree with the test writers, plus round trips of real OpenMW-CS files. The real check is running `guarconv esm check` and `bsa stats` on an actual Morrowind install.

### Engine (`source/`, C, devkitPPC + libogc)

- `core/`: arenas, file I/O, logging
- `gfx/`: video/GX setup, 2D drawing; later the 3D renderer
- `input/`: device polling, action mapping, pointer, last-used-device tracking
- Planned: `world/` (cells, streaming), `scene/` (meshes, skinning), `ui/`, `script/` (MWScript interpreter), `audio/`, `game/` (stats, dialogue, combat)

The Makefile flattens object files into `build/`, so **every .c file needs a unique name**, even across subfolders.

### Memory plan

| Pool | Where | Contents |
|---|---|---|
| Frame arena | MEM1 | Per-frame scratch, reset every frame |
| Cell slots | MEM1 / MEM2 | One arena per loaded cell: display lists, collision, references |
| Shared asset cache | MEM2 | Textures and meshes reused across cells (common rocks, flora, architecture), LRU-evicted |
| UI arena | MEM1 | The currently open menu's widgets and text |
| World state | MEM2 | Save-relevant changes (moved items, dead NPCs), capped and budgeted |
| Audio | MEM2 | Streaming buffers, DSP ADPCM |

Hot data (display lists, collision, actors being processed) goes in MEM1; bulk data in MEM2. Real budgets get set once converted cells can be measured. Heavy cells to measure first: Vivec cantons, Balmora, Ald-ruhn.

### World streaming

Follow the original engine's structure: a 3×3 grid of exterior cells around the player, and interiors as fully separate cells. Preload approaching cells from SD in a low-priority libogc thread. Keep a tight AI processing range, as OpenMW does. AI moves along the ESM pathgrids, so no navmeshes. Physics is OpenMW's actor box moved by a port of its movement solver over static geometry.

## Rendering on the Wii

TEV stages are the "shaders": each stage is a configurable lerp between two inputs plus an add. Morrowind's materials are simple (base texture × vertex color × lighting, plus occasional detail, decal, and glow maps), so the converter assigns each material a prebuilt TEV configuration. tevsl (a small TEV shader-like language) is worth studying.

Techniques to use:

1. **Per-vertex hardware lighting** matches the original engine, which is also vertex-lit. Route global lights (sun, ambient) and local lights (torches, lanterns) through the two color channels, GX_COLOR0 and GX_COLOR1, as Factor 5 described for GameCube.
2. **Hardware fog** with the range-adjustment table (`GX_SetFogRangeAdj`) so fog stays correct at screen edges when turning. Fog does real work hiding the draw distance. It's core, not decoration.
3. **Indirect texturing** for water ripples, heat haze over lava and near Red Mountain, and magic effects.
4. **EFB copies** (`GX_CopyTex`, render-to-texture) for:
   - water refraction (copy the scene, sample it through a rippling indirect texture)
   - subtle bloom via progressively downscaled copies, for magic and lava
   - blob shadows under actors
   - the local map: render the cell top-down once on load, copy to a texture, use it in the UI
   - blurred world behind menus, which helps oversized text read cleanly
5. **Alpha-tested foliage** loses early-Z (depth test must happen after texturing), so draw it after opaque geometry.
6. **Display lists and compressed vertex formats** everywhere, baked by the converter.

Learning resources: Dolphin's **FIFO player** (record a frame of a commercial Wii game and step through its exact GX state), the public decompilation projects (Twilight Princess, Wind Waker, Mario Kart Wii), and the libogc headers and examples.

## UI: Xbox-style, oversized

The target is the **Xbox version's UI**, adapted and enlarged. It was designed for a 640×480 CRT with couch-distance text, which is essentially the Wii's output. Its core idea is grid-based "block-by-block" focus navigation instead of a mouse cursor.

Primary reference: **OpenMW's "Enable Controller Menus" setting**, whose mappings mostly follow the Xbox version: D-pad navigation, a hint bar of the current menu's buttons at the bottom, L2/R2 to switch the Map, Inventory, Magic, and Stats tabs, L1/R1 for inventory and barter filters. Its source is public and answers design questions without decompiling anything.

Design rules:

- **640×480 virtual canvas**, origin top-left. In widescreen the canvas widens left and right (`draw2d_left()` / `draw2d_right()`), so 4:3 layouts stay centered and edge-anchored elements use the extra space.
- **Title-safe area:** keep important content in the middle 90% (`UI_SAFE_X` = 32, `UI_SAFE_Y` = 24).
- **Oversized by design:** fewer, larger elements per screen (e.g. an inventory of about 5×3 big cells, paged with the shoulder buttons) rather than scaled-up PC layouts.
- **No hover tooltips:** a fixed info panel shows details of whatever is focused.
- **Crisp text:** fonts are baked at exact sizes, never upscaled. The vertical copy filter (deflicker) softens text: sharp (filter off) by default in 480p, filtered when interlaced. See `video_set_sharp_copy()`.
- **One focus model:** each focusable widget stores its up/down/left/right neighbors. The D-pad moves focus, A activates, B backs out, shoulders switch tabs. The Wii Remote pointer focuses whatever it's over, and A activates the same way. When the pointer leaves the screen or loses the sensor bar, hide the cursor and fall back to D-pad focus.
- **Build order:** HUD and dialogue window first (needed once NPCs exist), then inventory and the four-tab menu.

## Input

Supported devices: GameCube controller, Wii Remote (with IR pointer), Wii Remote + Nunchuk, and Classic Controller.

- **Action layer:** raw buttons map to logical actions (`ACTION_ACTIVATE`, `ACTION_BACK`, `ACTION_TAB_NEXT`, …) through one binding table per device. The game and UI only read actions. A binding fires when all its bits are held, so combos work.
- **Last-used device** decides which button prompts are shown and whether the pointer is visible.
- **Prompts as tokens:** hint text like `{Activate} Take  {Back} Close` resolves to the icon for the active device from a glyph atlas. Draw original prompt icons; don't reuse Xbox or other console art.
- **Pointer:** light smoothing plus a small dead zone; big UI targets make it forgiving.
- **Gameplay with Wii Remote + Nunchuk:** Nunchuk stick moves, pointer aims, camera turns when the cursor nears the screen edge (as in Metroid Prime 3). Make turn zone and speed configurable.
- **GameCube button budget is tight:** one shoulder button (Z), no Back/Select, no stick clicks. Use Z as a modifier or hold-vs-tap for less common actions. The Classic Controller Pro is closest to the Xbox layout.
- Optional flourish: map chop/slash/thrust to Wii Remote swing directions, always with a button fallback. (Implemented in `input/swing.c`: sideways slashes, downward chops, upward thrusts. Off by default, `input.motion_attacks`: the maintainer chose pointer aiming first; swings may return as an option, maybe with MotionPlus.)
- Current bindings in `input.c` are **placeholders**. Real layouts still need designing.
- Dev exit: HOME on Wii Remote or Classic, Start+Z on GameCube.

## Roadmap

The build order lives in [roadmap.md](roadmap.md), which replaces the short list that used to be here. The first real goal is still the tech demo: walking from Seyda Neen to Balmora. The optimization techniques are in [optimizations.md](optimizations.md), and current progress is in [status.md](status.md).

Scope cuts to reach for if needed: main quest only, no spellmaking or enchanting, vanilla content only (large landmass mods won't fit the memory budget).

## Development environment

- Host: CachyOS (Arch-based), pacman, bash as the default shell.
- Toolchain: devkitPro `wii-dev` (devkitPPC + libogc), installed through devkitPro's pacman repository.
- Build: `make`, `make dolphin`, `make run` (wiiload, needs `WIILOAD=tcp:<wii-ip>`), `make package` (SD-ready `dist/apps/<name>/`).
- Dolphin is the main dev environment (fast iteration, debugger), and the scripted runs (`make autotest`) run in it without a screen. Real hardware reveals what Dolphin hides, especially memory and timing, so test on the console at milestones, in batches.

## Working agreements for AI assistance

- **Do what's already established and works: follow OpenMW.** For behavior, mechanics, and how a system is built (its algorithms, numbers, and order of steps), port what OpenMW does rather than inventing something new, and prefer OpenMW over the original game where they differ: the original didn't have time to balance its mechanics, and many are broken. Change something only for a Wii-specific reason (memory, the single CPU core, the fixed-function GPU, the controllers), and record the reason in status.md under Deviations. (The maintainer's rule, after a home-made player body didn't match OpenMW's box.)

- **Verify libogc/GX APIs against the actual headers** (`$DEVKITPRO/libogc/include`) and libogc examples before using them. libogc is niche and easy to hallucinate. Don't guess function names, struct fields, or enum values.
- **You can't see the screen.** Rendering bugs get described or screenshotted by the user. Ask for that rather than assuming output is correct.
- **Keep modules small and focused.** Work with relevant headers and files in context, not the whole codebase.
- **Budget memory explicitly.** Any new system should say which arena or pool it lives in. No streamed allocations on the general heap.
- **Prefer offline work.** If something can move into the converter, it should.
- **Test automatically first; batch the Wii tests.** Check work with the PC tests (`make test`) and scripted runs of the game in Dolphin (`make autotest`: tests/game/), adding a test or a script for each fix and feature, so the maintainer isn't pulling the SD card out every few minutes. Ask for hardware testing once there's significant progress, as one batch, and for what only the Wii can tell: speed, memory, and how it feels to play. (The maintainer's request.)
- **Put testing and verification requests in one consolidated list at the end of a response**, not scattered through it.
- Be honest about difficulty and scope. This is a long project; realistic estimates beat encouraging ones.

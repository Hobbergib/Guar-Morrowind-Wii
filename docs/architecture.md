# Architecture

This is the current design and its status. For the project's intent, and the reasons behind these choices, read [soul.md](soul.md) first.

## Guiding rules

1. **Do the hard work offline.** Anything that can be computed on a PC (format conversion, endian swapping, mesh flattening, collision simplification, distant-land generation, script compilation) happens in the converter. The Wii only loads and draws.
2. **Fixed budgets, enforced at build time.** Every cell must fit its memory slot. The converter measures and reports. Nothing should first fail at hour six of a playthrough.
3. **No fragmentation.** Streamed content lives in arenas that are reset whole. The general heap is only used for long-lived allocations at startup.
4. **One target.** There is exactly one piece of hardware. No abstraction layers the Wii doesn't need.
5. **Frame rate over looks.** A steady frame rate matters more than any visual feature. Nothing goes in that can't hold the frame budget (see Performance).
6. **Plain code over clever code.** Other people will maintain this. Prefer obvious C and Python to compact tricks, and explain *why* in comments. See [CONTRIBUTING.md](../CONTRIBUTING.md).
7. **Bare minimum first.** Get each piece working end to end in its simplest form before adding features to it.

## Performance

**Target:** a locked 30 fps in the 3D world (every frame under 33.3 ms) and 60 fps in menus. This is a starting point, to be revisited once real cells can be measured. A frame that sometimes takes 40 ms is worse than one that always takes 33.

How we keep it:

- **Measure from day one.** The engine shows CPU time per frame, and later GPU time, as an on-screen bar. Every feature is judged by what it does to that bar in the heaviest scene it appears in.
- **Budgets, not hopes.** Each system gets a slice of the frame (for example rendering, physics, AI, scripts), and the converter checks per-cell limits (triangles, draw calls, textures, references) at build time.
- **Work scales with distance, not with world size.** Actors far from the player aren't simulated (see "actors processing range" below). Distant scenery is pre-merged.
- **No surprises mid-frame.** No file loading, heap allocation, or shader-like setup on the main thread during gameplay. Loading happens in the background, before it's needed.
- **Cheap GX paths first.** Pre-built display lists, compressed textures (CMPR), and a small fixed set of TEV material setups chosen by the converter.

## Ideas borrowed from OpenMW

[OpenMW](https://gitlab.com/OpenMW/openmw) solves many of the same problems, and since both projects are GPL-3.0, its code can be adapted here (see CONTRIBUTING.md).

OpenMW is built for modern PCs, though: several CPU cores, programmable shaders, and gigabytes of RAM. What transfers best is its **knowledge**: exact file formats (NIF, ESM, BSA) and the game's rules as the original engine applies them. Its **runtime designs** only carry over when they fit a single-core CPU, a fixed-function GPU, and 88 MB of RAM. The Xbox edition (below) is often the better model for those.

| OpenMW technique | Where in OpenMW | Guar version |
|---|---|---|
| **Cell preloading** in a background thread, including cells behind nearby doors and the grid the player is heading toward | `apps/openmw/mwworld/cellpreloader.cpp`; `[Cells] preload *` settings | Stream the next cells from disc/SD into their cell arenas on a background thread; predict from player velocity and nearby doors |
| **Actors processing range**: AI, animation, and physics only run for actors within a distance (default 7168 units) | `[Game] actors processing range` | Same idea with a smaller range, tuned to the frame budget |
| **Mesh optimization at load**: flatten static transforms, remove redundant nodes, merge geometry | `components/resource/scenemanager.cpp` (SceneUtil optimizer) | Done once by the converter: each static NIF becomes one pre-transformed, merged display list per material |
| **Object paging**: merge many small static objects into chunks, with a size-based cutoff for distant ones | `apps/openmw/mwrender/objectpaging.cpp` | Converter pre-merges static objects per cell (and per LOD) into batched display lists |
| **Distant terrain** as a quadtree with levels of detail and composite (pre-blended) textures | `components/terrain/quadtreeworld.cpp`, `compositemaprenderer.cpp` | Converter bakes terrain LOD chunks and pre-blended textures; the Wii only picks which chunk to draw |
| **Small feature culling**: skip objects smaller than a couple of pixels | `[Camera] small feature culling` | Per-object screen-size check; distant clutter is dropped |
| **Resource cache with expiry**: meshes and textures stay cached for a few seconds after last use | `components/resource/*`; `[Cells] cache expiry delay` | Shared asset cache in MEM2 with LRU eviction (see Memory plan) |
| **Async physics** on worker threads | `[Physics] async num threads` | The Wii has a single CPU core, so not directly. Instead keep collision simple: pre-built, simplified collision from the converter |

## Lessons from the Xbox edition

Morrowind's 2002 Xbox release ran on hardware close to the Wii's, so its trade-offs are a better guide than a modern PC engine's.

| | Original Xbox | Wii |
|---|---|---|
| CPU | 733 MHz Pentium III | 729 MHz PowerPC (Broadway) |
| RAM | 64 MB, shared | 88 MB: 24 MB fast MEM1 + 64 MB MEM2 |
| GPU | NV2A, programmable shaders | Hollywood, fixed-function (TEV stages, no shaders) |

What it did, and what Guar takes from it:

- **Controller-first menus.** Selection moved block by block with the controller instead of a mouse cursor. Guar's UI works the same way (see UI): a D-pad focus grid, with the Wii Remote pointer as an extra option.
- **Analog walking.** How far you push the stick decided between walking and running, with no always-run toggle. Guar's movement already comes from the stick as -1..1, so this is how it will work.
- **Shorter view distance, closer fog.** Guar does the same, but uses the converter to add cheap pre-merged distant scenery within the frame budget.
- **Memory pressure.** On a very long load, the Xbox version sometimes secretly rebooted the console to clear its memory, as Todd Howard later explained. Guar's memory design is meant to make that unnecessary. Streamed content lives in arenas that are reset whole, so loading a save or changing area can't leave memory fragmented.
- **Saving only through the menu.** The Xbox had no quick save. Guar can offer quick save, since saves go to the SD card.

The Wii has no programmable shaders, which the Xbox did have. Effects like the Xbox's water need to be rebuilt from TEV stages and EFB copies.

If you own the Xbox version or its manual, screenshots or video of its menus would help when designing Guar's UI.

## Memory plan

The Wii has 24 MB of fast MEM1 and 64 MB of MEM2, and a single 729 MHz CPU core.

| Pool | Where | Contents |
|---|---|---|
| Frame arena | MEM1 | Per-frame scratch, reset every frame |
| Cell slots | MEM1 / MEM2 | One arena per loaded cell: display lists, collision, references |
| Shared asset cache | MEM2 | Textures and meshes reused across cells, LRU-evicted |
| UI arena | MEM1 | The currently open menu's widgets and text |
| World state | MEM2 | Save-relevant changes (moved items, dead NPCs), capped |
| Audio | MEM2 | Streaming buffers, DSP ADPCM |

Hot data (display lists, collision, the actors being processed) goes in MEM1. Bulk data goes in MEM2. Budgets get filled in once real cells can be measured.

## Engine modules

- `core/`: arenas, file I/O, logging
- `gfx/`: video and GX setup, 2D drawing, later the 3D renderer (TEV material setups, fog, EFB-copy effects)
- `input/`: device polling, action mapping, pointer, last-used-device tracking
- Planned: `world/` (cells, streaming), `scene/` (meshes, skinning), `ui/` (layouts, focus, fonts, prompts), `script/` (MWScript interpreter), `audio/`, `game/` (stats, dialogue, combat)

## UI

- All layouts use a 640x480 virtual canvas. In widescreen the canvas widens left and right (`draw2d_left()` / `draw2d_right()`) so 4:3 layouts stay centered and edge-anchored elements use the extra space.
- Keep important content inside the title-safe area (`UI_SAFE_X`, `UI_SAFE_Y`).
- Oversized by design: fewer, larger elements per screen, and a fixed info panel instead of hover tooltips.
- One focus model: the D-pad moves focus through a grid of neighbors, and the Wii Remote pointer focuses whatever it's over. A activates either way.
- Fonts are rendered offline at exact pixel sizes into IA4/IA8 atlases.
- Prompt text uses action tokens like `{Activate} Take`, resolved to the icon for the last-used device.
- Reference for layouts and controller mappings: OpenMW's "Enable Controller Menus" setting, which mostly follows the Xbox version. It has a hint bar of the current menu's buttons, L2/R2 to switch the Map, Inventory, Magic, and Stats tabs, and L1/R1 for filters.
- Build order: the HUD and dialogue window first, then inventory and the four-tab menu.

## Rendering plan

Details and reasons are in [soul.md](soul.md), under "Rendering on the Wii". In short:

- Each material gets a prebuilt TEV setup chosen by the converter. Morrowind's materials are simple: base texture × vertex color × lighting, plus the occasional detail, decal, or glow map.
- Per-vertex hardware lighting, like the original engine. The sun and ambient light go through one color channel, torches and lanterns through the other.
- Hardware fog with range adjustment. It hides the draw distance, so it's core, not decoration.
- Indirect texturing for water ripples, heat haze, and magic effects.
- EFB copies (render-to-texture) for water refraction, subtle bloom, blob shadows, the local map, and a blurred world behind menus.
- Alpha-tested foliage is drawn after opaque geometry.
- Converter-baked display lists with compact vertex formats: 16-bit fixed-point positions and 8-bit normals.

## Plugins

Any mix of master files and plugins is supported: `Morrowind.esm`, `Tribunal.esm`, `Bloodmoon.esm`, community masters such as `Tamriel_Data.esm`, and any number of `.esp` plugins on top. OpenMW's `.omwgame`/`.omwaddon` files use the same format and work too. Masters and plugins go through exactly the same merge; a master is simply a file that others list as a dependency.

Plugin support happens in the converter, not on the Wii:

1. The player picks a load order: masters then plugins, given on the command line or read from an OpenMW `openmw.cfg`. The converter checks that each file's masters are loaded before it.
2. `loadorder.py` merges it the way the original engine and OpenMW do:
   - Most records: the last file to define a record ID wins; a deleted record is removed.
   - Cells: the cell's own fields come from the last file, but references (placed objects) merge one at a time. A reference's identity is *the file that created it plus its number in that file*, so plugins can each move, delete, or add single objects without clobbering each other.
   - Dialogue: responses are inserted, replaced, and deleted individually using their "previous response" links, so dialogue from many plugins interleaves.
3. `vfs.py` resolves assets the same way the game does: loose files beat archives, later directories and later archives win. Mods that replace meshes and textures just work.
4. The converter bakes the merged world. The engine loads one set of pre-baked files and never knows plugins exist.

Consequences:

- Plugins cost nothing at runtime: no merge on boot, no per-plugin memory.
- Changing the load order means re-running the converter.
- Plugin scripts (MWScript) are compiled offline along with everything else.
- Saves must name references by *(content file, reference number)*, not by position, so a save stays valid when the load order changes. The converter keeps that identity for every reference it bakes.

Not handled yet: moved references (`MVRF`) are kept but not relocated to their new cell; leveled lists are last-wins, as in the original game (merging them like tes3merge could be an option).

`guarconv plugins merge` prints what each file adds, changes, and deletes, and which records several plugins fight over. `--out` writes the merged result as one `.esp` so it can be checked in OpenMW-CS or other tools.

## Input

Each device has a binding table that maps raw buttons to actions (`input.c`). The game only reads actions. Supported devices: GameCube controller, Wii Remote (with IR pointer), Wii Remote + Nunchuk, and Classic Controller. The current bindings are placeholders.

### Motion controls

- **Cursor:** the Wii Remote's IR pointer drives the UI cursor, smoothed and mapped onto the widescreen-aware canvas (`input/pointer.c`). Near the screen edges the remote's camera starts losing the sensor bar. That's normal on every Wii, so the pointer keeps following the aim a little past the edges (the cursor sits on the edge) and holds its last position for about a third of a second if tracking drops.
- **Looking around:** with a Wii Remote, pointing toward the edges of the screen turns the camera, and pointing past an edge turns at full speed, as in Metroid Prime 3. The middle of the screen is a dead zone, so you can aim without turning. GameCube uses the C-stick, Classic uses the right stick.
- **Weapon swings:** `swing.c` watches the accelerometer and turns a physical swing into one of Morrowind's three attacks:
  - side to side: **slash**
  - up and down: **chop**
  - a forward push: **thrust**

  The direction comes from the first few frames of the motion, measured against a running gravity estimate, so it doesn't matter how the remote is tilted. How hard you swing becomes the attack's strength, which replaces Morrowind's hold-to-charge.
- The cursor is held still during a swing, because the IR camera loses the sensor bar mid-swing.
- **Buttons instead:** every device also has an Attack button (hold to charge, release to swing). It picks the attack type the way Morrowind does: moving forward or back thrusts, strafing slashes, standing still chops. Motion attacks can be turned off (`input_set_motion_attacks`).
- Swings are ignored while a Classic Controller is in use.
- **Thrusts** start at a lower acceleration than slashes and chops: 0.9 g forward, versus 1.3 g for a swing. A straight push lacks the wrist whip that makes swings spike; on hardware, thrusts needed a forceful push before this change.
- **Wind-ups:** people pull the remote back before a strong thrust. A backward pull isn't an attack; the detector waits up to half a second for the push that follows. On hardware, strong thrusts came out as chops before this change, because the pull-back was taken as the attack.
- The test scene shows each swing's measured push (forward, up, sideways in g) and the strongest motion of the last second. Use them to tune `swing.c` from real numbers.

**GameCube controllers** work in any of the four ports, so a broken socket doesn't matter. Buttons from every port count; the sticks come from the port used most recently.

The pointer-look dead box (`LOOK_BOX`) and turn speed will become player settings.

The swing thresholds are first guesses. Tune them on hardware and in Dolphin: map "Swing" under the emulated Wii Remote's Motion Simulation settings. `tests/host/test_swing.c` pins down the intended behavior with synthetic traces and runs on a PC.

Ideas not built yet:

- a Nunchuk flick to cast the readied spell
- a shield-bash gesture
- optional **Wii MotionPlus** support. Its gyroscope measures rotation, which would make telling slashes, chops, and thrusts apart much more reliable. It must stay optional, since most players don't have one.

### Keyboard (planned)

Both the Wii and Dolphin support a USB keyboard (in Dolphin: Config > Wii > "Connect USB Keyboard"), and libogc has a driver for it (`wiikeyboard/keyboard.h`). It will be added as one more input device with its own binding table, like the controllers. It's useful for typing (character names, the console, search) and for PC-style controls. Nothing else in the engine needs to change for it, because game code only reads actions.

## Roadmap

### Done

- [x] Repository, build system, CI, converter skeleton
- [x] Video, GX, and input test running in Dolphin
- [x] Motion input: pointer look, swing-to-attack, button attacks (needs tuning on hardware)
- [x] Converter: read ESM/ESP, merge a load order (records, cell references, dialogue), asset VFS

### Next: one Morrowind model on screen

The smallest end-to-end slice of the real pipeline: one static model and its texture, from the player's own game data, drawn by the engine at a steady frame rate.

1. [x] **Frame timer.** Measures CPU and GPU time per frame, the worst frame, and missed refreshes, and shows them as a bar (`core/frametime`, `gfx/perfbar`).
2. [x] **Converter: textures** (`texture.py`, `guarconv texture`). Read DDS files and write a Wii texture. DXT1, opaque DXT3/5, and cut-outs become CMPR (4 bits per texel); smooth alpha becomes RGB5A3. Mipmaps are kept and oversized textures are capped. `guarconv texture check` converted all 6,245 textures of Morrowind with Tribunal and Bloodmoon without a failure.
3. **Converter: static meshes.** Read the NIF parts a static object needs (nodes, triangle shapes, texture properties). Flatten the node transforms and merge geometry that shares a material. Then write a small Guar model file with compact vertex formats (16-bit fixed-point positions, 8-bit normals) and a ready-to-run GX display list per material.
4. **Engine: file loading.** Read converted files from the SD card (`sd:/guar/`), using Dolphin's SD card folder when emulating.
5. **Engine: 3D basics.** A perspective camera, one textured and lit material setup, and a fly camera driven by the existing input (sticks, or Wii Remote pointer turning).
6. **Try it** on a simple static object from your own `Morrowind.bsa`, in Dolphin and on hardware. Check the frame-time bar.

### Later (in rough order)

- [ ] Render one static interior cell, such as the Census and Excise Office in Seyda Neen, and fly through it (with the per-cell budget report)
- [ ] Font atlas and text rendering; first oversized UI screen
- [ ] Exterior terrain; 3x3 cell streaming with per-cell arenas and background preloading
- [ ] Collision and walking, for example from Seyda Neen to Balmora. **This is the tech-demo milestone.**
- [ ] Distant land (converter-generated LOD)
- [ ] Actors: skinned animation, with a processing range
- [ ] Dialogue and the MWScript interpreter
- [ ] Inventory, magic, map, and stats menus
- [ ] Combat, saves, and full quest compatibility
- [ ] USB keyboard support

Scope cuts to reach for if needed: main quest only, no spellmaking or enchanting, vanilla content only (large landmass mods won't fit the memory budget).

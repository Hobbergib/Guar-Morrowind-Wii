# Architecture

## Guiding rules

1. **Do the hard work offline.** Anything that can be computed on a PC (format conversion, endian swapping, mesh flattening, collision simplification, distant-land generation, script compilation) happens in the converter. The Wii only loads and draws.
2. **Fixed budgets, enforced at build time.** Every cell must fit its memory slot. The converter measures and reports. Nothing should first fail at hour six of a playthrough.
3. **No fragmentation.** Streamed content lives in arenas that are reset whole. The general heap is only used for long-lived allocations at startup.
4. **One target.** There is exactly one piece of hardware. No abstraction layers the Wii doesn't need.

## Memory plan

The Wii has 24 MB of fast MEM1 and 64 MB of MEM2.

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

## Plugins

Plugin support happens in the converter, not on the Wii:

1. The player picks a load order: masters (`.esm`) then plugins (`.esp`), given on the command line or read from an OpenMW `openmw.cfg`.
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

- **Cursor:** the Wii Remote's IR pointer drives the UI cursor, smoothed and mapped onto the widescreen-aware canvas.
- **Looking around:** with a Wii Remote, pointing toward the edges of the screen turns the camera. The middle of the screen is a dead zone, so you can aim without turning. GameCube uses the C-stick, Classic uses the right stick.
- **Weapon swings:** `swing.c` watches the accelerometer and turns a physical swing into one of Morrowind's three attacks:
  - side to side: **slash**
  - up and down: **chop**
  - a forward push: **thrust**

  The direction comes from the first few frames of the motion, measured against a running gravity estimate, so it doesn't matter how the remote is tilted. How hard you swing becomes the attack's strength, which replaces Morrowind's hold-to-charge.
- The cursor is held still during a swing, because the IR camera loses the sensor bar mid-swing.
- **Buttons instead:** every device also has an Attack button (hold to charge, release to swing). It picks the attack type the way Morrowind does: moving forward or back thrusts, strafing slashes, standing still chops. Motion attacks can be turned off (`input_set_motion_attacks`).
- Swings are ignored while a Classic Controller is in use.

The swing thresholds are first guesses. Tune them on hardware and in Dolphin: map "Swing" under the emulated Wii Remote's Motion Simulation settings. `tests/host/test_swing.c` pins down the intended behavior with synthetic traces and runs on a PC.

Ideas not built yet: a Nunchuk flick to cast the readied spell; a shield-bash gesture.

## Roadmap

- [x] Repository, build system, converter skeleton
- [x] Motion input: pointer look, swing-to-attack, button attacks (needs tuning on hardware)
- [x] Converter: read ESM/ESP, merge a load order (records, cell references, dialogue), asset VFS
- [ ] Video, GX, and input test running in Dolphin and on hardware
- [ ] Converter: read NIF, emit a flattened, quantized display list
- [ ] Converter: DDS to CMPR
- [ ] Render one static interior cell and fly a camera through it
- [ ] Font atlas and text rendering; first oversized UI screen
- [ ] Exterior terrain, 3x3 cell streaming with per-cell arenas
- [ ] Collision and walking
- [ ] Distant land (offline-generated LOD)
- [ ] Actors: skinned animation
- [ ] Dialogue and the MWScript interpreter
- [ ] Inventory, magic, map, and stats menus
- [ ] Combat, saves, and full quest compatibility

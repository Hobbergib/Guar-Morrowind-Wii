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

## Input

Each device has a binding table that maps raw buttons to actions (`input.c`). The game only reads actions. Supported devices: GameCube controller, Wii Remote (with IR pointer), Wii Remote + Nunchuk, and Classic Controller. The current bindings are placeholders.

## Roadmap

- [x] Repository, build system, converter skeleton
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

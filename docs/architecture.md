# Architecture

This is the current design. For the project's intent and the reasons behind these choices, read [soul.md](soul.md) first. The build order is in [roadmap.md](roadmap.md), optimization techniques in [optimizations.md](optimizations.md), and current progress in [status.md](status.md).

## Guiding rules

1. **Do the hard work offline.** Anything that can be computed on a PC (format conversion, endian swapping, mesh flattening, collision simplification, distant-land generation, script compilation) happens in the converter. The Wii only loads and draws.
2. **Fixed budgets, enforced at build time.** Every cell must fit its memory slot. The converter measures and reports. Nothing should first fail at hour six of a playthrough.
3. **No fragmentation.** Streamed content lives in arenas that are reset whole. The general heap is only used for long-lived allocations at startup.
4. **One target.** There is exactly one piece of hardware. No abstraction layers the Wii doesn't need.
5. **Frame rate over looks.** A steady frame rate matters more than any visual feature. Nothing goes in that can't hold the frame budget (see Performance).
6. **Plain code over clever code.** Other people will maintain this. Prefer obvious C and Python to compact tricks, and explain *why* in comments. See [CONTRIBUTING.md](../CONTRIBUTING.md).
7. **Bare minimum first.** Get each piece working end to end in its simplest form before adding features to it.

## Performance

**Target:** a locked 30 fps in the 3D world (every frame under 33.3 ms) and 60 fps in menus. This is a starting point, to be revisited once real cells can be measured. *Now a setting: `video.world_fps` (60 since build d5066ba measured Raven Rock and Seyda Neen at 8–10 ms; 30 for an even pace) makes the cell page wait for a whole number of refreshes a frame (`video_end_frame()` counts retraces with libogc's post-retrace callback); other pages run at the TV's rate.* A frame that sometimes takes 40 ms is worse than one that always takes 33.

How we keep it:

- **Measure from day one.** The engine shows CPU time per frame, and later GPU time, as an on-screen bar. Every feature is judged by what it does to that bar in the heaviest scene it appears in.
- **Budgets, not hopes.** Each system gets a slice of the frame (for example rendering, physics, AI, scripts), and the converter checks per-cell limits (triangles, draw calls, textures, references) at build time.
- **Work scales with distance, not with world size.** Actors far from the player aren't simulated (see "actors processing range" below). Distant scenery is pre-merged.
- **No surprises mid-frame.** No file loading, heap allocation, or shader-like setup on the main thread during gameplay. Loading happens in the background, before it's needed.
- **Cheap GX paths first.** Pre-built display lists, compressed textures (CMPR), and a small fixed set of TEV material setups chosen by the converter.

## Ideas borrowed from OpenMW

[OpenMW](https://gitlab.com/OpenMW/openmw) solves many of the same problems, and since both projects are GPL-3.0, its code can be adapted here (see CONTRIBUTING.md).

OpenMW is built for modern PCs, though: several CPU cores, programmable shaders, and gigabytes of RAM. What transfers best is its **knowledge**: exact file formats (NIF, ESM, BSA) and the game's rules. Guar follows OpenMW's behavior, including its bug fixes, rather than vanilla's (see "Behavior baseline" in roadmap.md). Its **runtime designs** only carry over when they fit a single-core CPU, a fixed-function GPU, and 88 MB of RAM. The Xbox edition (below) is often the better model for those.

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
| Pack index | Heap, once when the pack opens | 16 bytes per file (about 180 KB for every model and texture), kept until exit (`core/pack.c`) |
| Cell slots | MEM2, 15 MB, taken once at start-up below where `malloc` grows into MEM2 (`world/cellslots.c`) | One arena per loaded exterior cell: 15 slots of 1 MB, for the 3×3 and up to six cells ahead, each with its cell file, its land and the land's mesh, its tables (the ids of its models and textures, its lights), and the compiled scripts its objects run, read by the loader in pack order (`script/scriptstage.c`; copied into the scripts arena when first run, so the main loop doesn't read the SD card for them). An interior uses the whole region as one arena; exteriors and interiors unload each other. Later: collision, and MEM1 for hot data |
| Shared asset cache | MEM2, 18 MB, taken once at start-up (`scene/assets.c`); its table (2,048 files, about 170 bytes each) and its loader's stack in .bss | Every model and texture something loaded uses (the 3×3's cells, an interior, the model viewer), each once, with reference counts. Files nobody uses stay until their room is needed, the least recently released first. Placed first fit (`core/blockalloc.c`); when the free room is in pieces, the main loop slides files together at the start of a frame, while the GPU is idle, 256 KB a frame (1 MB took 10–14 ms on the Wii) |
| Frame profiler | .bss, about 3 KB (`core/hitch.c`) | The slowest frames since `hitches` was last typed and of the whole run (8 each), with up to 16 named parts each |
| Collision near the player | .bss, 72 KB (`scene/player.c`) | The triangles near the player, 2,048 at most, gathered again each frame from the shown cells' land and placed objects. Each model's collision lives in its `.gmd`, in the asset cache |
| Wireframe lines | Heap, 4 MB, taken the first time anything is drawn as a wireframe (`scene/wireframe.c`) | The debug setting `render.wireframe`'s line lists, kept by model until the buffer fills, then made again |
| UI arena | MEM1 | The currently open menu's widgets and text |
| World state | MEM2, 3,256 KB, taken once at start-up (`world/worldsave.c`) | Save-relevant changes, one per changed object (disabled, deleted, moved; later dead NPCs and the rest): up to 64,000 objects at 48 bytes, and a 256 KB hash index. A change that doesn't fit is refused, never made by dropping an older one; the log warns at 90%. A cell's copy of its moved objects goes in its slot |
| Scripts | The loaded scripts: a 256 KB arena from the heap at start-up (`script/scriptstore.c`), 256 at a time with a hash index in .bss. Script variables: 564 KB of MEM2, taken once at start-up (`script/localscripts.c`) | The compiled scripts in use, loaded when first run, from the cell slots where the loader read them or else from the pack (all dropped and loaded again when full, never while one runs). Every scripted object's variables, kept for the game: a hash table of 8,192 objects (24 bytes each) and 256 KB of variables, shared with the global scripts' (a table of 1,024, 116 bytes each). Full is refused (that object's script doesn't run, and the log says so), never made room for. The functions' names (`pack/functions.txt`, 21 KB, and 8 bytes for each of its 858 lines) from the heap once at start-up (`script/scriptnames.c`) |
| Console | MEM2: the console arena (64 KB) and the game's IDs (`pack/scriptids.bin`, 12 bytes an ID), taken once at start-up (`script/consolescript.c`) | Every C++ allocation while a typed line compiles and runs (OpenMW's compiler), dropped after the line; the table of the game's functions (about 500) on the heap, once at start-up |
| Loading screen | MEM2, 600 KB (660 KB with 528 lines), taken once at start-up (`ui/loadscreen.c`); the list of splash names on the heap, once | The loading screen's background: a splash picture read from the pack as it shows, or a copy of the EFB (the world just before a load in a game); one or the other, never both |
| Fonts | Heap, two blocks taken at start-up and kept (`gfx/font.c`): the game's font (30 KB) and one as big as the biggest menu font in the pack (64 KB), which a newly chosen menu font is read into | The menus' font, for all the interface's text; the game's font, for when it can't be read |
| Window pieces | MEM2, 64 KB taken once at start-up (`ui/uiskin.c`), about 48 KB used | The game's window textures (borders, caption blocks, button frame, divider) for every menu |
| Audio | MEM2 | Streaming buffers. Today: the music's 1 MB ring of IMA ADPCM blocks, taken once at start-up (`core/mem2.c`); three 4 KB PCM buffers and the reader thread's 32 KB stack in .bss |

Hot data (display lists, collision, the actors being processed) goes in MEM1. Bulk data goes in MEM2. Budgets get filled in once real cells can be measured.

## Engine modules

- `core/`: arenas, the frame timer, the settings registry and file, the debug console, the log, storage (SD and USB), and game data (the pack)
- `gfx/`: video and GX setup, 2D drawing, later the 3D renderer (TEV material setups, fog, EFB-copy effects)
- `input/`: device polling, action mapping, pointer, last-used-device tracking
- `scene/`: converted models (`model.c`: checking `.gmd` files and drawing their display lists; `skinpose.c`: a skinned model's matrices for GX's matrix palette), the shared asset cache that loads models and textures (`assets.c`), cells and land (`cell.c`, `terrain.c`), the cell and model viewer pages (`cellview.c`, `modelviewer.c`), and wireframe lines (`wireframe.c`); later skinning
- `world/`: the cell slots and the loader that streams cells into them (`cellslots.c`)
- `audio/`: music (IMA ADPCM through ASND)
- `ui/`: the menus (`menu.c`: the main menu, the hint bar, held directions repeating; `optionsmenu.c`: settings on tabs), the focus model (`focus.c`), the menus' text and colours (`uitext.c`), the console's on-screen keyboard (`consolepad.c`, `padkeys.c`) and a script's MessageBox with buttons (`msgbox.c`, drawn by `msgboxview.c`).
- `script/`: the MWScript interpreter (`scriptvm.c`, `scriptfmt.c`: OpenMW's, in C), compiled scripts from the pack (`scriptstore.c`), running them (`scriptrun.c`), the objects' and the global scripts every frame (`localscripts.c`, `globalscripts.c`, `scriptlocals.c`: the objects' variables) the game's functions (`scriptops.c`, and `scriptmove.c` for moving objects, numbered as OpenMW's compiler numbers them in `opcodes.h`) and the names of those it doesn't have (`scriptnames.c`); the console's MWScript (`consolescript.c`, through OpenMW's compiler in `consolecompile.cpp`, its memory in `consolearena.cpp`: Guar's only C++). The game's globals are in `world/globals.c`, with the calendar (`world/gametime.c`).
- `third_party/openmw/`: OpenMW's MWScript compiler and interpreter, unchanged (`tools/scriptc` builds the compiler for the PC).
- Planned: `game/` (stats, dialogue, combat)

## UI

- All layouts use a 640x480 virtual canvas. In widescreen the canvas widens left and right (`draw2d_left()` / `draw2d_right()`) so 4:3 layouts stay centered and edge-anchored elements use the extra space.
- Keep important content inside the title-safe area (`UI_SAFE_X`, `UI_SAFE_Y`).
- Oversized by design: fewer, larger elements per screen, and a fixed info panel instead of hover tooltips.
- One focus model: the D-pad moves focus through a grid of neighbors, and the Wii Remote pointer focuses whatever it's over. A activates either way.
- Fonts are the game's own bitmap fonts, converted offline into IA4 atlases (`fonts/*.gfn`, `gfx/font.c`); text is laid out as MyGUI does for OpenMW (`gfx/fontlayout.c`). The menus' text is in a font the player picks (`fonts/menu/*.gfn`: three of the game's, three free ones baked by `tools/make_menufonts.py`), each with its line cut to its letters so one layout fits them all.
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

**Models today** (`scene/model.c`, format in [formats.md](formats.md)): the converter flattens each NIF into vertex arrays plus one display list per material, all indexed with 16-bit indices, using vertex format 2 (draw2d has 0 and 1). Each position is stored relative to the model's center at the model's own scale, and that center and scale go into the model matrix, so one vertex format serves every model at full 16-bit precision. Per batch the engine sets the vertex descriptor, one lit color channel (material color from the batch or the vertex colors, ambient plus the emissive color), one TEV stage (texture × color), the alpha test and blending from the NIF's alpha settings, and the cull mode. GX treats clockwise triangles as front-facing while Morrowind's front faces are counterclockwise, so models cull with `GX_CULL_FRONT`. The light is a fixed sun in the viewer; a cell sets its own (`model_set_lighting`). 3D drawing happens before `draw2d_begin()`, and `model_end()` restores the alpha and cull state the 2D code assumes.

**Cells today** (`scene/cell.c`, `scene/cellview.c`, `world/cellslots.c`; format in [formats.md](formats.md)): the converter writes each cell's placed objects grouped by model, each with its world matrix and bounding sphere precomputed. **Streaming:** outside, the cell page keeps the 3×3 of exterior cells around the camera loaded: when the camera enters another cell, the cells that left the 3×3 are unloaded and the new ones queued (the middle first, then the sides, then the corners). Arriving somewhere, the loading screen stays until all nine are in, as in OpenMW, and every creature in range is on the ground. **Loading ahead:** six more slots hold cells past the 3×3 the camera is heading for, queued after the 3×3 once the camera, at its speed, will move the 3×3 past a side within twice a row's expected load time (three cells at the recent load time, which rises fast after a slow load and falls slowly) plus a second; so on a slow drive it starts earlier. Heading for one side, the row of three past it; for two (diagonally), the row past the sooner one, the corner, and the other row's two cells by the corner, which covers a diagonal move and a straight one first. A side stays chosen until it's 1.5 times the lead away, and the order of two sides changes only when one is half a second sooner, so a wavering heading doesn't flip them. Cells loaded ahead lie past the view distance, so they aren't drawn. They stay while their slots aren't needed (the camera may turn back, or pause), and the farthest from the camera go first when slots are needed; everything past the 5 × 5 around the camera is unloaded. The log says when it starts and, at each crossing, how many of the new cells were already loaded. A loader thread, below the main loop's and the music reader's priority, loads each queued cell into its slot: the cell file, which asks the shared asset cache for its models, then the land, whose mesh it builds while the cache reads them, and the land's ground textures; then it waits until the cache has every model and texture. The **asset cache** (`scene/assets.c`) has a loader thread of its own, just above the cell loader's priority: it reads every wanted file, models first (each model wants its textures as it loads), each kind in pack order from where the last read ended. A model's texture ids are written over the texture names in its file. Files stay cached while anything references them (a cell, a model, the viewer) and after, until their room is needed; a file nobody has used for longest goes first, and when there's room in total but not in one piece, the main loop slides files together at the start of a frame (`assets_maintain()`), a step at a time, while the loader waits. Drawing takes no lock: what's drawn is referenced, so it can't be evicted, and only the main loop moves files; a file counts as complete only after the main loop has dropped the GPU's caches since it arrived. Neither loader touches GX (another thread would interleave commands in the FIFO); both log through the log's queue for other threads (`log_drain()`), and read the pack under a mutex (one file handle). Once a frame, before drawing, the main loop shows finished cells (dropping the GPU's vertex and texture caches, since new data may sit where an unloaded cell's was) and logs each load, with how many of its files were already cached. A cell unloaded while it's loading is cancelled; the slot frees when the loader lets go (whether it lets go is decided under the slots' lock, so wanting the cell again can't take back a cancel the loader already acted on). Slots are only reused, and references only dropped, at the start of a frame, after the GPU has finished the last one. The camera must be 512 units into another cell before the 3×3 moves, so hovering at a border doesn't unload and reload a row. Drawing: every cell's land, then every cell's solid batches, then every cell's blended objects together, farthest first (`cell_draw_blended()`, sorted by sphere center, as OpenMW sorts them), so blending goes over all of them and nearer glass over farther; the record of which light each GX slot holds lasts the frame. Each frame the cell page builds a view from its free-fly camera, sets the cell's light (interiors: AMBI's ambient and sunlight, with the sun in OpenMW's fixed interior direction), and `cell_draw()` tests every object's sphere against the view frustum in view space (four sides through the eye, near and far), then draws what's left in two passes: solid and alpha-tested batches, then purely blended ones (queued across the cells and sorted farthest first), so glass blends over every solid object. Blended batches whose texture became a 1-bit cut-out get an alpha test from the converter, so most foliage and sails are drawn with the solid ones and write depth. **Point lights:** the converter picks up to seven lights per object and gives every light one of GX's hardware light slots 0-6 (the sun has slot 7), so that lights sharing an object never share a slot. Each frame the engine puts the cell's lights into view space once; per object it loads a light only when its slot holds a different one, sets the channel's light mask, and GX lights every vertex in hardware (`GX_AF_SPOT` with the angle term at 1, so `1 / (k0 + k1 d + k2 d²)`, as OpenMW's fixed-function lights). **Terrain today** (`scene/terrain.c`; format in [formats.md](formats.md)): the converter writes each exterior's land compactly (heights, normals, colors, and every quad's ground texture, edges already joined to the neighbors as OpenMW joins them), and the Wii builds the mesh when it loads the cell: positions (x, y, height / 8) in 16 bits, and display lists of strips along each row, per 16 × 16-quad chunk and set of up to four textures. Drawing uses vertex format 3 and two color channels: COLOR0 lights the vertex colors with the sun, COLOR1 carries the four texture weights. TEV stages add texture × weight (swap tables spread the red, green, or blue weight; the fourth is the alpha), then multiply by the light: the whole blend in one pass, with texture coordinates generated from the position. Chunks are culled by their spheres. Not yet: point lights on terrain, distant land, and OpenMW's alternating quad diagonals.

**Walking today** (`physics/sweep.c`, `physics/mover.c`, `scene/player.c`, `scene/cellcollide.c`, `tools/converter/collision.py`; formats in [formats.md](formats.md)): the converter works out each model's collision triangles as OpenMW does (a RootCollisionNode's shapes, else all of them; none with an NC string) and puts them in the model's `.gmd` with a tree of boxes, so collision lives in the asset cache once per model, not per placed copy; it also writes the player's box, from `base_anim.nif`'s "Bounding Box" node as OpenMW's `findBoundingBox` reads it, to `pack/actors.txt`, and the first-person eye: OpenMW's camera follows the first-person skeleton's "Camera" or "Head" node, so the converter poses that skeleton (`xbase_anim.1st.nif` for a man of a race that isn't beast, as OpenMW chooses) at the start of its idle animation, evaluating the `.kf`'s keys as OpenMW does, and writes the head and "Bip01 Neck" from the feet, scaled by the race's height (`tools/converter/firstperson.py`). The Wii turns the head about the neck by three quarters of the view's pitch, as OpenMW's first-person neck does, then by the facing (`scene/eyepoint.c`). Each frame the player gathers the triangles in a box around them: the land's from its heights (split as it's drawn), and each placed object's whose sphere reaches the box, found through its model's tree with the box turned into the model's space, then placed as the object is and kept only if it overlaps the box (`physics/coltree.c`). Everything is relative to the player's feet, so floats keep their precision far from the world's origin. The physics is a port of OpenMW's (`apps/openmw/mwphysics`): an axis-aligned box swept through the triangles (Bullet's convex sweep there; an exact separating-axis sweep here, 13 axes per triangle, ignoring what the box moves away from or along, as OpenMW's `ActorConvexCallback` does), and `MovementSolver::move` and `Stepper::step` on top, step for step: sliding with seam handling, walls treated as vertical when on the ground, stepping up 34 with the 10- and 20-unit attempts for vanilla's stairs, the ground test with its offset of 1 and step-down of 62, slopes over 46° sliding, gravity 9.8 yards a second squared, and before each step OpenMW's push out of whatever the box overlaps (`MovementSolver::unstuck`). Physics runs as OpenMW's does, in fixed steps of a 60th of a second, as many a frame as the time built up holds (up to 10, fewer while steps cost much), with the player drawn between the last step's start and end (`physics/fixedstep.c`), so movement doesn't depend on the frame rate. Plain C, tested on a PC, and compared step by step with OpenMW's own `MovementSolver` running on Bullet (`tools/physref`, in `make test`: 51 shapes at 60 and 30 frames a second). Items (what can be picked up) don't collide, as in OpenMW: the converter flags their references and the gather skips them. What the stick asks for is OpenMW's too (`physics/movement.c`): walk, run, and jump speeds by its formulas from the game's settings (written by the converter into `pack/actors.txt`) and a fresh character's stats, strafing at three quarters, a jump as `CharacterController` starts one, steering at about half in the air; the mover carries jumps and falls as OpenMW's inertia. The first-person view bobs as OpenMW's (`scene/headbob.c`), on the view only: the eye the world streams around stays put. The player is held while the cell under them hasn't loaded, and falling 10 s with nothing below puts them back and flies. `tcl` switches to flying through everything; `below` logs what collides under the player. Doors (`scene/facing.c`, `cellview.c`): what the view faces is the nearest hit of a ray against the same collision triangles (objects and land) within OpenMW's activation distance; a door's destination comes from its cell file, and going through it switches cells the way `coc` and `coe` do, with the destination instead of the cell's start, under a loading screen. Arriving, the player is traced down onto the ground as OpenMW's World::adjustPosition does. Doors that swing (`scene/doors.c`) turn through world-state moves, so the drawn object, its collision, and what's saved all follow from one place.

**World state today** (`world/worldstate.c`, `world/worldsave.c`, `scene/cellstate.c`; format in [formats.md](formats.md)): what has changed in the world, one entry per changed object, named as Morrowind and OpenMW name placed objects: the content file that created it (its place in the load order) and its number in that file, which the converter writes into each cell file. A hash table with linear probing finds an object's change; removing one (an object enabled again where it started) shifts the rest of its run back, so there are no tombstones. The logic is plain C, tested on a PC with a random run against a plain array; the Wii side takes its memory from MEM2 and logs refusals. Each change to the pool counts up a generation; before drawing, each shown cell that saw an older generation looks up the objects that changed since (the pool remembers the last 16 changes; past that, or after a load, all of its objects): disabled and deleted ones aren't drawn, moved ones are drawn where they are now (the first move copies the cell's placed objects into its slot, so the cell file stays as loaded for `memcheck`). Moved objects keep their cell and their lights until objects can cross cells (Phase 10). Debug commands change it (`pick`, `disable`, `enable`, `nudge`, `unmove`, `ws`), and scripts (Phase 7: Enable and Disable, moving, turning and scaling); the player comes later (Phase 10). A script's turn is drawn in OpenMW's inverse order (a flag in the change); an object a script sends to another cell is hidden in its own until objects cross cells.

**Music today** (`audio/music.c`, `audio/ima.c`): the exploration tracks, shuffled, through libogc's ASND (it plays PCM; ADPCM on the DSP would need Nintendo's microcode, so the CPU decodes IMA ADPCM, under 1% of it). A reader thread, at a lower priority than the main loop (so it runs while the main loop waits for the GPU or the next frame), reads a track 16 KB at a time into a 1 MB ring (about 21 s ahead) and opens the next track as one ends, so tracks follow without a gap. ASND's voice callback runs in the audio interrupt every 21 ms and decodes the next 4 KB PCM buffer from the ring, so the music keeps going while the main loop is busy (a cell load), as long as the ring lasts. Tracks are 48 kHz, ASND's mixing rate: it resamples other rates by repeating samples. The reader only counts what it did; the main loop writes the log.

**Fog:** hardware fog (`GX_FOG_PERSP_LIN`) with GX's range adjustment table, so the screen edges fog like the middle. Interiors use OpenMW's formula without distant land: from the view distance × (1 − the cell's fog density) to the view distance, none at density 0; exteriors a plain fog from half the view distance until weather exists. Objects wholly past the view distance (`view.distance`, 6144) are culled, so nothing beyond the fog is drawn, and the background is the fog color. The projection's far plane is further out: the view distance plus twice the biggest bounding sphere among the shown cells' objects and land, so nothing drawn crosses it (clipping at the far plane cost Vivec 4–5 ms a frame). Near heavy places and snowy regions the distance eases down to `view.short_distance` (3072): heavy when the shown 3x3's objects add up to more than `view.heavy_triangles` (500,000; only Raven Rock's 3x3s, up to about 860,000, go over it, the next busiest about 460,000), snowy when a cell the converter flags (its region's weather has snow or blizzards: 78 of Solstheim's exteriors) is in the 3x3. Raven Rock is limited by the GPU's vertices (status.md). **Debug toggles** (settings): `render.textures`, `render.lighting`, `render.point_lights`, `render.fog`, `render.wireframe`, `render.blend_cutouts`, `render.geometry` (objects' state without their triangles), `render.culling`, `render.viewport` (the 3D view in part of the screen), and the cell page's `render.terrain` and `render.objects`; the `perf` command (`scene/perfprobe.c`) draws a still view with each of these off in turn, and at half the view distance, and reads the four GPU counters `GX_InitXfRasMetric()` sets up, at the start of the frame and when the GPU finishes it (a hook in `video_end_frame()`). Wireframe turns each model's display lists into one `GX_LINES` list of position indices (every triangle edge) the first time a copy of it is in view, into a 4 MB buffer of its own, and draws it unlit. **Cut-outs:** batches that are alpha tested and also blended (most foliage) are drawn alpha tested only, since nothing is sorted yet and a leaf's blended edge would hide the leaves behind it; `render.blend_cutouts` blends them again. Not yet: terrain, flickering lights, sky, water, actors, and sorting blended objects.

## Plugins

Any mix of master files and plugins is supported: `Morrowind.esm`, `Tribunal.esm`, `Bloodmoon.esm`, community masters such as `Tamriel_Data.esm`, and any number of `.esp` plugins on top. OpenMW's `.omwgame`/`.omwaddon` files use the same format and work too. Masters and plugins go through exactly the same merge; a master is simply a file that others list as a dependency.

Plugin support happens in the converter, not on the Wii:

1. The player picks a load order with a **profile** (`profiles.py`): the official content, then each extra plugin, archive, and data folder named in the profile, in order. With no profile, a build is vanilla. The Morrowind install is found automatically (`install.py`) or given with `--data`. The converter checks that each file's masters are loaded before it.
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
  - downward: **chop**
  - upward: **thrust**

  Pushing toward or away from the screen does nothing. The direction comes from the first few frames of the motion, measured against a running gravity estimate, so it doesn't matter how the remote is tilted. How hard you swing becomes the attack's strength, which replaces Morrowind's hold-to-charge.
- The cursor is held still while a swing is being read and for 160 ms after it (`swing.pointer_hold_ms`), because the IR camera loses the sensor bar mid-swing. It used to stay held until the remote settled, which froze the cursor while waving the remote around.
- **Buttons instead:** every device also has an Attack button (hold to charge, release to swing). It picks the attack type the way Morrowind does: moving forward or back thrusts, strafing slashes, standing still chops. Motion attacks can be turned off (`input_set_motion_attacks`).
- Swings are ignored while a Classic Controller is in use.
- **Why upward is a thrust:** a forward push was the thrust at first. With only an accelerometer, though, a pull-back, the push that stops it, and the forward part of a hard slash all look like forward pushes, and several rounds of tuning on hardware didn't separate them reliably. Reading only the plane facing the screen avoids the problem. MotionPlus, if added, could bring a real forward thrust back.
- **Precision isn't the goal.** Wii games that use a plain Wii Remote get their feel from timing and pointing, not from reading swing direction exactly. Swings are judged by that standard.
- The test scene shows each swing's measured push (forward, up, sideways in g) and the strongest motion of the last second. Use them to tune `swing.c` from real numbers.

**Wii Remote setup:** a remote starts with buttons only, and its accelerometer and IR camera come on a second after it connects. Turning them on while libogc was still setting up a Nunchuk or Classic Controller left the attachment unrecognized.

**GameCube controllers** work in any of the four ports, so a broken socket doesn't matter. Buttons from every port count; the sticks come from the port used most recently.

The pointer-look dead box (`LOOK_BOX`) and turn speed will become player settings.

The swing thresholds are first guesses. Tune them on hardware and in Dolphin: map "Swing" under the emulated Wii Remote's Motion Simulation settings. `tests/host/test_swing.c` pins down the intended behavior with synthetic traces and runs on a PC.

Ideas not built yet:

- a Nunchuk flick to cast the readied spell
- a shield-bash gesture
- drawing a bow by pulling the Nunchuk back (as in Wii Sports Resort's archery), and aiming crossbows with the pointer (which also suits the Wii Zapper)
- optional **Wii MotionPlus** support. Its gyroscope measures rotation, which would make telling slashes, chops, and thrusts apart much more reliable. It must stay optional, since most players don't have one.

### Keyboard

The Wii supports a USB keyboard, and libogc has a driver for it (`wiikeyboard/keyboard.h`). `input/keyboard.c` reads it; for now it only types into the debug console. Later it becomes one more input device with its own binding table, like the controllers, for typing (character names, search) and PC-style controls. Nothing else in the engine needs to change for it, because game code only reads actions. Dolphin can emulate one (Config > Wii > "Connect USB Keyboard"), but only its Windows version reads the keys, so on Linux the keyboard is tested on a real Wii.

## Settings and the debug console

**Settings registry** (`core/settings.c`): every tunable value is registered once, with a key such as `swing.start_g`, a type (bool, int, float), a range, and a line of help. The value itself stays in the module that uses it. Swing and pointer tuning live in structs (`swing_tuning()`, `pointer_tuning()`) so they can be registered; `input.c` registers them, plus the look and stick dead zones and motion attacks. The console works from the registry, and so will the settings file (Phase 1) and the settings menu (Phase 6). The table is fixed-size static memory.

**Debug console** (`core/console.c`, drawn by `gfx/consoleview.c`): a command line over the top of the screen, opened with ` or F1 on a USB keyboard. It has built-in `help`, `get`, `set`, `reset`, and `clear`, and other modules add commands with `console_add_command()`. Its output (512 lines, for scrolling back) and history are fixed buffers in static memory (about 37 KB of .bss in MEM1). The console knows nothing about keyboards or drawing, so it's unit-tested on a PC (`tests/host/test_console.c`). In Phase 7, MWScript commands (`coc`, `tgm`, ...) come through the same console.

Adding a tunable: give the variable a home in its module, then register it with `settings_add_float/int/bool` at startup. It shows up in `get` straight away, and is saved in `settings.cfg` when changed.

**Settings file** (`core/settingsfile.c`): `guar/settings.cfg`, loaded after every module has registered its settings. Only settings that differ from their defaults are written, so improved defaults reach players who never changed them. It's saved after every change from the console, through a temporary file that's then swapped in.

## Storage and logging

**Game data** (`core/gamedata.c`): converted files come from the pack, `guar/data/guar.pak` (`core/pack.c`, format in [formats.md](formats.md)), or from loose files in `guar/data` when there's no pack. The pack's index is read once; each file is then one seek and one read.

**Storage** (`core/storage.c`): all file access goes through here. At start-up the SD card and USB drive are both mounted (libfat, now FatFs underneath, with a 512 KB sector cache per device on the general heap, allocated once: 16 pages of 32 KB). The device with a `guar` folder holds the data; USB wins if both do. Reads and writes block for now; streamed game data will use a loader thread (Phase 4). FatFs (as devkitPro builds it, without its fast-seek table) seeks forward from where a file is, but backward from the file's first cluster, following the cluster chain, so many reads from the pack go in pack order: a cell reads its models sorted by position, then every texture they use, sorted (`texture_cache_load` in `scene/model.c`).

**Log** (`core/log.c`, `core/logfile.c`): `log_info("category", ...)` and friends. Lines collect in a 16 KB static buffer and go to `guar/logs/guar.log` on errors, a nearly full buffer, start-up, and exit, and for warnings at the start of the next frame, at most once a second (each write opens, appends to and closes the file: a cell arriving with dozens of script warnings was dozens of SD writes in one frame), so writing to the SD card never interrupts a quiet frame. One write takes 30–45 ms on the Wii, so a thread of its own makes it (priority 35, above the loaders: it hardly uses the CPU, and a write isn't left half done behind a cell's mesh): the main loop copies the text to it and goes on, and keeps the text when it's still busy with the last. Errors, start-up's and exit's text are written there and then, after whatever the thread was given. Memory: 32 KB of .bss (the text handed over and the thread's stack). Every line also goes to the debug console and to stdout (Dolphin's OSReport log).

**Debug overlay** (`gfx/debugoverlay.c`): tracked arenas (`debugoverlay_track_arena`) bottom left; bottom right what the page adds (`debugoverlay_printf`: the cell page's drawn objects and triangles), draw calls per frame, frame times, and the frame-time graph (`gfx/perfbar.c`, two seconds of history in `core/framegraph.c`). Text is drawn pixel for pixel (`debugtext_draw_crisp`), with no panels. Toggled with a button combo (`ACTION_DEBUG_OVERLAY`) or the `debug.overlay` setting.

**Draw calls:** each `draw2d_rect()` is one draw call (`GX_Begin`). Debug text sends a whole string as one call (`draw2d_textured_begin/quad/end`); drawing glyphs one at a time made the test scene cost 764 draw calls a frame, against 64 now.

## Roadmap

The build order, with what's done so far, is in [roadmap.md](roadmap.md). Current progress and measurements are in [status.md](status.md).

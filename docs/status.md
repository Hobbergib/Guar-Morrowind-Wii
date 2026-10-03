# Guar: status

A short, current snapshot: what's done, what's been measured, where the code differs from the plans, and what needs deciding. Update it after every work session that changes something (see "Reporting back" in [optimizations.md](optimizations.md)). The phases are in [roadmap.md](roadmap.md).

**Current phase:** Phase 1 (developer tooling) is done: its goal, a readable log on both SD and USB with live overlay stats, is met on the Wii. Left over: two deferred pieces: the loader thread and the SD/USB preference setting (both wait for game data), plus a crash-handler log flush. Phase 2, the converter core, is under way: the NIF reader reads every model in the game, static models convert to display lists, and builds follow the content policy (vanilla unless a profile names extra files; the install is found automatically). The pack file holds every static model and texture, and the viewer on the Wii browses all 6,859 of them. The budget report measures what each cell costs, and the viewer's grid test measured the Wii: memory is comfortable, draw calls are affordable (about 1.5 µs of CPU each), and **triangles are the constraint**. Writing models as triangle strips made the GPU 1.6–2 times faster on the Wii (0.05–0.07 µs per triangle, from 0.11–0.12), so a median 3x3 exterior (262,000 triangles) is now about 16 ms of GPU time before culling. A model viewer page, the first step of Phase 3, draws them: **the first Morrowind model, the barrel, is on screen on a real Wii**, textured and lit. **Phase 3 has started:** the pack now holds every cell's placed objects, and a cell page flies through one (the Census and Excise Office by default) with frustum culling and the cell's own light; **the Census and Excise Office flies on a real Wii**, with nothing misplaced or turned the wrong way, at about 1 ms of CPU and 2.6 ms of GPU time with the whole room in view. Point lights work on the Wii (the Census office at about 1 ms CPU and 3.8 ms GPU from the entrance; the Mages Guild in Balmora at 1.45 ms and 5 ms), and fog and the debug toggles are in, waiting for a hardware run. Loading a cell takes 4–5 s, which needs work before walking between cells (see open questions). Phase 0 is done apart from testing the Nunchuk on hardware (it works in Dolphin). Parts of Phase 2 (ESM merge, textures) were built early. Motion controls are parked at "good enough" until MotionPlus support.

---

## Done

**Engine (runs in Dolphin and on a PAL Wii):**
- Video and GX setup; 2D drawing on a 640×480, widescreen-aware canvas.
- Input action layer:
  - GameCube controllers in all four ports.
  - Wii Remote alone, with Nunchuk, or with a Classic Controller.
  - The last-used device decides what's shown.
- **Pointer:** smoothing and a jitter dead zone. Near the edges it keeps tracking past the screen (using libogc's smoothed IR position) and holds its position through short dropouts. Pointer-look turns at full speed past an edge.
- **Wii Remote swings** become Morrowind's attacks, measured against gravity so remote tilt doesn't matter: sideways is a slash, down is a chop, up is a thrust. Pushes toward or away from the screen are ignored. Every device also has a button attack with Morrowind's direction rule. Swing logic is tested on a PC (`tests/host/`).
  - History: the thrust was a forward push at first. Three rounds of hardware testing (a lower thrust threshold, then wind-up handling, then tracking gentle pull-backs) kept turning pull-backs and hard slashes into thrusts, so the maintainer suggested up-is-thrust. The wind-up and speed tracking were removed with it.
- **Nunchuk and Classic Controller work in Dolphin** (stick, buttons, pointer). They weren't recognized before: libogc turned on the accelerometer and IR camera at the same moment it set up the attachment, and the attachment's setup stopped after its first step. The remote now starts with buttons only and turns the rest on a second after it connects (`update_wiimote_setup` in `input.c`). Found by logging Dolphin's Wii Remote traffic.
- **Settings registry** (`core/settings.c`): swing, pointer, look, and stick tuning are registered settings with ranges and help text. Fixed table in static memory.
- **Debug console** (`core/console.c`, `gfx/consoleview.c`) with **USB keyboard** input (`input/keyboard.c`): ` or F1 opens it; `help`, `get`, `set`, `reset`, `changed`, `keyboard off`, `clear`; a movable cursor (arrows, Home, End, Delete); held keys repeat; history and scrolling; output wraps at spaces. Changed settings are marked with `*`. About 10 KB of static memory. Tested on a PC (`tests/host/test_console.c`) and drawn in Dolphin; typing needs a real Wii, because Dolphin only reads the emulated keyboard on Windows.
- **Storage** (`core/storage.c`): mounts the SD card and USB drive, uses the one with a `guar` folder (USB first), and creates the folder on the SD card if neither has it. Safe saves through a temporary file. Only a drive's first partition is used, and it must be FAT (libogc's libfat has no exFAT or NTFS driver); a drive whose first partition isn't FAT, like a Ventoy stick, is logged and skipped. Checked in Dolphin with a card image laid out like Ventoy's.
- **Log** (`core/log.c`, `core/logfile.c`): levels, categories, a 16 KB buffer, `guar/logs/guar.log` with the previous run kept as `guar.prev.log`, mirrored to the console and Dolphin's log.
- **Settings file** (`core/settingsfile.c`): `guar/settings.cfg`, changed settings only, loaded at start-up and saved after each change.
- **Build version** (git hash) on screen and at the top of the log; `make sd` copies to the SD card only when it's mounted and prints the version; `make sdlog` prints the log from the card. Added after a test ran the previous build because the card wasn't mounted when copying.
- **Debug overlay** (`gfx/debugoverlay.c`): build, storage, arena usage and peaks, draw calls, Wii Remote reports, frame times, and the frame-time bar; toggled with Z + D-pad Down, 1 + 2, or ZL + ZR, and remembered.
- **Batched debug text:** one draw call per string instead of per character.
- **CI** also runs the converter tests on Windows and macOS. One test compared paths as text, which would have failed on Windows; it now compares paths.
- **Diagnostics:** the test scene shows the Wii Remote's reports per second and marks the pointer `(held: swing)` while a swing freezes it.
- **Frame timer:** CPU time, GPU wait, worst frame in the last second, and missed refreshes, as text and a bar (the "measure from day one" item).
- **Debug text** from a built-in 8×8 font (one I4 texture, flushed with `DCFlushRange` per the cache-flush Day one rule).
- Arena allocator.
- **Model viewer** (`scene/model.c`, `scene/modelviewer.c`). The overlay counts its display lists after the 2D draw calls ("26 + 2 lists"): a second page of the test scene that loads converted models (`.gmd`) and their textures (`.gtx`) from `guar/data`, listed in `models.txt`, and draws them with GX: indexed display lists, a lit color channel, a texture stage, alpha test and blending, culling. Orbit camera on the sticks (or pointing at the screen edges), zoom and model switching on the D-pad, `view` console command. `grid <n>` draws the model n×n times (up to 30×30) to measure the cost per draw call; the overlay counts every copy. Start or + switches pages. The model and its textures live in an 8 MB viewer arena. Checked in Dolphin with a textured test cube, which matches the converter's PC preview.

**Converter (Python, standard library only):**
- BSA reader.
- ESM/ESP reader and writer.
- **Load-order merge** following the original engine and OpenMW:
  - records: the last file wins
  - placed objects: merged one at a time, by (creating file, number)
  - dialogue: responses ordered per topic by their previous-response links
- Asset lookup across data folders and BSAs, with loose files winning.
- **DDS → Wii textures (`.gtx`):**
  - DXT1, opaque DXT3/5, and cut-outs become CMPR, at 4 bits per texel.
  - Smooth alpha becomes RGB5A3.
  - Mipmaps are kept, and the size is capped.
  - The CMPR layout was checked against Dolphin's decoder.
- **NIF reader** (`nif.py`): every record type OpenMW reads for Morrowind's NIF version (4.0.0.2): nodes, shapes, materials, textures, skinning, animation, particles, lights. A file only counts as read if it parses to the last byte and every link points at a real record. Ported from OpenMW's `components/nif`. Tested with files built in the tests, plus the one Morrowind-version file in PyFFI's test suite. Reads all 7,481 of the game's models and animations.
- **Model conversion** (`mesh.py`, `.gmd` files, see formats.md): flattens a model's node tree, drops what OpenMW hides (collision, hidden nodes, shadows, editor markers), works out each shape's material as OpenMW does (texture, wrap, alpha, material colors, vertex color mode, depth and two-sided flags), merges shapes per material, and writes quantized vertex arrays (16-bit positions, 8-bit normals, 16-bit texture coordinates, RGBA8 colors), each deduplicated separately, with one GX display list per material, its triangles joined into strips (`triangle_strips`; the hardware grid test showed the GPU's cost follows triangles). Skinned shapes, particles, and lines are left out for now.
- `mesh preview`: a small software renderer that draws a `.gmd` file, with its textures, to a PNG from the same data the Wii reads.
- **Content policy** (`profiles.py`, `install.py`): builds use only the official content (Morrowind.esm, Tribunal.esm, Bloodmoon.esm and their BSAs, whichever are installed) unless a profile names extra plugins, archives, or data folders one by one; other files in Data Files are left out. Profiles are OpenMW-style text files in `~/.config/guar/profiles/`; `profile new/show/list`. Commands that write output show a non-vanilla profile's files and ask first (`--yes` skips). `--openmw-cfg` is gone: adopting another tool's load order is what the policy rules out.
- **Install detection** (`data find`): Steam (default folders, Flatpak, Snap, and every library in libraryfolders.vdf), the Windows registry key the Steam and GOG installers write, GOG through Heroic, Lutris, and Wine, and openmw.cfg's data folders (only to find Morrowind.esm). No more `--data` in everyday commands.
- **Morrowind.ini import** (`ini.py`, `guarconv ini`): the 573 values OpenMW's importer copies (weather, lighting, water, moons, font colors, and more), renamed and typed the way OpenMW does, read from the Morrowind.ini next to Data Files over OpenMW's own defaults. The tables are generated from OpenMW's source (`gen_ini_keys.py`); the level-up messages and character-creation questions in those defaults are left out, since they're the game's own text and only come from the player's Morrowind.ini.
- **Pack file** (`pack.py`, `core/pack.c`, `core/gamedata.c`; formats.md): every static model and the textures it uses in one file, `guar/data/guar.pak`, with a sorted index of 64-bit name hashes read once at start-up and 32-byte-aligned data; it records the profile and content files that built it (`pack info`, console `pack`). Written to a .tmp and renamed, so a failed build leaves nothing. The viewer pages through every model in the pack: hold left/right, or `view <name>`. The C reader is tested on a PC, including reading a pack the Python writer made.
- **Cells in the pack** (`cells.py`; `.gcl` in formats.md): every cell with something to draw, 64 bytes per placed object: its world matrix (OpenMW's rotation order; actors turn about Z only) and bounding sphere, grouped by model. Interiors keep their AMBI light (dark ones brightened as OpenMW does by default) and the spot where a door into them leads, which is where the camera starts. `pack/cells.txt` lists them. Moved references (MVRF) stay in their original cell for now.
- **Cell page** (`scene/cell.c`, `scene/cellview.c`): opens first when the pack has cells; Start or + steps on to the model viewer and the input test page. Free-fly camera (stick or D-pad to move, C-stick or pointing at the edges to look, R/L or 2/1 for up and down, hold A for speed). Loads the cell and its models into a 16 MB MEM2 arena, each texture once; culls objects outside the view frustum by their spheres; draws solid batches, then blended ones; lights with the cell's ambient and sunlight. Console: `coc "<name>"` (or part of a name), `coe x y`, `cells <text>`. The console now takes quoted arguments.
- **Point lights** (`cells.py`, `scene/cell.c`): every LIGH placed in a cell, at its model's AttachLight node, with OpenMW's attenuation from Morrowind.ini. The converter picks up to seven lights per object (those that reach it, strongest first) and gives each light a GX slot so that an object's lights never share one; the Wii loads a light into a slot only when it changes, and GX does the lighting per vertex. Negative lights and lights that start off are left out; flicker and pulse aren't animated yet. The cell page shows the cell's lights and how many loads a frame takes.
- **Fog and view distance** (`scene/model.c`, `scene/cellview.c`): hardware fog with range adjustment; interiors use OpenMW's formula from the cell's fog density and color, exteriors a plain fog for now; the background is the fog color. `view.distance` (6144 by default) is also the far plane, so nothing past the fog is drawn.
- **Debug render toggles** (settings): `render.textures`, `render.lighting`, `render.fog`.
- **Budget report** (`budget.py`, `guarconv budget`): for every cell, the memory of the models and textures its objects use (each once, the pack's sizes), the 3x3 neighborhood for exteriors, draw calls (a batch per placed object), and triangles, with the 3x3 neighborhood's draw calls and triangles (all nine cells drawn, before culling) for exteriors; the heaviest cells, the cells soul.md says to watch, and `--budget-mb` to flag cells over a limit. Terrain and unconverted objects (creatures, NPCs) aren't counted yet, and the report says how many objects that leaves out.
- `data uses MODEL`: the objects that use a model and the cells that place them, with OpenMW's `coc`/`coe` command for each, to compare a converted model with the game.
- Tools for testing on real data without sharing files: `esm check`, `plugins merge`, `texture check`, `texture preview`, `mesh check` (also converts every model in memory), `mesh info`, `mesh preview`.

**Project:**
- GPL-3.0-only license.
- CI builds the `.dol` and runs every test and format check on each push.
- Pinned formatters (`make format`).
- Contributor docs, setup guide, testing checklist.

---

## Measured

| What | Result | Conditions |
|---|---|---|
| Test scene frame time | CPU 0.20–0.29 ms, GPU wait 0.60 ms, worst 0.81 ms, 0 missed | PAL Wii (50 Hz), hardware |
| Test scene frame time | CPU about 0.15 ms | Dolphin (headless build, software Vulkan) |
| Content files | Morrowind.esm, Tribunal.esm, and Bloodmoon.esm all read back byte for byte | Steam copy |
| Merged world | 357,692 placed objects, 31,822 dialogue responses, 2,887 cells. Tribunal overrides 1,028 records, Bloodmoon 1,043 | The three masters |
| Morrowind.bsa | 11,090 files, 295.5 MB: NIF 183.3 MB (5,798 files), DDS 94.2 MB (5,187), KF 18.1 MB (97) | Steam copy |
| All textures | 6,245 converted, 0 failures, 32–50 s | Maintainer's PC, all three BSAs |
| Texture memory | 147.5 MB as DDS → 195.6 MB (first version) → 173.5 MB (opaque DXT3/5 as CMPR) → **114.8 MB** (cut-outs up to 25% partly transparent as CMPR), 22% smaller than the DDS files | Whole game; the Wii only ever holds what nearby cells use |
| Texture formats | CMPR: 4,090 DXT1, 1,601 DXT3 cut-outs, 199 opaque DXT3, 91 DXT1 cut-outs. RGB5A3: 171 DXT3 and 13 RGBA with smooth alpha. RGB565: 80 RGBA | Whole game |
| Partly transparent texels per alpha texture | 0–1%: 113, 1–5%: 257, 5–10%: 704, 10–25%: 516, 25–50%: 116, 50–100%: 60 | Whole game |
| Light thrust | Forward push +1.25 g → thrust, 32% strength | PAL Wii, Wii Remote |
| Forceful thrust | Measured push −2.43 g (the pull-back), strongest motion +3.34 g forward → came out as a chop. Fixed by wind-up handling | PAL Wii, Wii Remote |
| Swings after the wind-up fix | Thrusts much more consistent. Moving the pointer quickly at a steady speed gives no attacks. A pull-back on its own gave small thrusts: fixed since | PAL Wii, Wii Remote |
| Swings after the pull-back fix | A pull-back before a thrust often registered as a thrust of about 30%, and the real thrust was missed. Reproduced in a PC test (27%) and fixed | PAL Wii, Wii Remote |
| Swings after the gentle wind-up fix | Some slashes, and hard sideways slashes, came out as thrusts; pull-backs triggered early, more so when forceful. Led to the up-is-thrust rule | PAL Wii, Wii Remote |
| Swings with up-is-thrust | Still inconsistent overall, but an upward tilt gives a thrust consistently. Judged good enough for now; revisit with MotionPlus | PAL Wii, Wii Remote |
| Swings, later check | Thrusts still come out too easily. Low priority; tune over time | PAL Wii, Wii Remote |
| Debug console and keyboard | All commands worked on the Wii with a USB keyboard | PAL Wii |
| Pointer "lag" while swinging and pressing buttons | Reproducible and temporary: the pointer showed `(held: swing)`. It was held until the remote settled (up to about a second, longer while waving), so continuous swinging froze it. Now held for 10 frames after a swing | PAL Wii |
| Wii Remote reports | About 90 a second (80–93), steady, on both the original and the off-brand remote | PAL Wii |
| Pointer lag after using the keyboard | Once, after console use and plugging the keyboard in and out a few times, the pointer became unusably laggy; gone after a restart and not reproduced. Cause unknown (see open questions) | PAL Wii |
| Test scene CPU time | 0.19–0.20 ms with the console closed (0.15–0.18 ms before the console); about 0.4 ms with the console open, mostly drawing its text | Dolphin (headless build) |
| Wii Remote reports | About 190 a second | Dolphin (emulated remote) |
| Settings file and log on an SD card | settings.cfg written after `set`, loaded on the next run (2 settings); guar.log written and rotated to guar.prev.log; log lines in Dolphin's OSReport log. Each settings save took about 60 ms (a hitch of a few frames, acceptable for console use) | Dolphin (headless build, emulated SD card with folder sync) |
| Start-up with storage | Mount USB (none) 0.12 s, SD 0.10 s; settings loaded by 0.23 s after start | PAL Wii, SD card |
| Settings saved across a restart | `set swing.start_g 1.6` was still set after exiting and restarting | PAL Wii, SD card |
| Draw calls in the test scene | 764 per frame with a call per text character; 64 after batching each string. CPU 0.24 → 0.21 ms | Dolphin (headless build) |
| All models and animations | 7,481 files (.nif and .kf, all three BSAs) read to the last byte, 0 failures, 2 s | Maintainer's PC |
| Model geometry | 41,854 shapes, all NiTriShape (no strips): 4.55 million vertices, 4.59 million triangles. 152 shapes share their data with another. Largest shape 10,552 vertices (`x\bm_ex_iceberg.nif`); the median model's largest shape has 152; 289 models have a shape over 1,000 | Whole game |
| Skinned and animated models | 3,069 skinned shapes in 556 files; keyframe controllers in 557 files, morphs in 273, particles in 271 | Whole game |
| Collision meshes | A RootCollisionNode in 3,399 models (drawn only for collision, never shown) | Whole game |
| Textures models name | 4,408 different; 45 not found in the game data (missing in the original game too, e.g. `test skull.psd`); 2 textures embedded in models | Whole game |
| Barrel (`o\contain_barrel_01.nif`) | 2 shapes, 356 vertices, 336 triangles, 2 textures, plus a 19-vertex collision shape | |
| Model conversion speed | About 6 µs per vertex in one process (a 25,000-vertex model in 0.15 s), so the whole game takes about 30 s of CPU time, spread over all cores | Synthetic model, container |
| Test cube in the viewer | Loaded in 1 ms (8 KB); drawn textured, lit, with back faces culled; matches the PC preview | Dolphin (headless build) |
| First real model on the Wii | `o\contain_barrel_01.nif`: 2 batches, 336 triangles, 2 CMPR textures (128×128, 128×32), 22 KB in memory, loaded from SD in 71 ms. Texture the right way up, no holes. CPU 0.16 ms, GPU 0.42 ms, worst 0.59 ms, 0 missed | PAL Wii, SD card |
| All models converted in memory | 6,859 models converted, 460 with nothing to draw yet (skinned or particles only), 0 errors, 12 s. 256.8 MB as NIF → 99.3 MB as `.gmd`; 20,343 batches, 3.40 million triangles. Most positions in one model 17,622 (`i\in_prison_ship.nif`, under the 65,536 limit of 16-bit indices); largest `.gmd` 920 KB (same model) | Maintainer's PC, all three BSAs |
| Left out of converted models | 8,342 hidden or collision shapes, 2,837 skinned shapes, 678 particle systems, 9 editor markers; 27 models use extra texture slots | Whole game |
| Five more models on the Wii, from USB | House (10 batches, 1,288 triangles, 103 ms to load), lighthouse (5 batches, 1,980 triangles, 109 ms; CPU 0.15 ms, GPU 0.60 ms, worst 0.75 ms), tree stump, vine trellis, ghost fence: all draw with the right shapes and textures. The trellis's hanging vines show pink, yellow, and orange bands and its leaves purple patches: the model's own vertex colors (see open questions). Viewer arena peak 345 KB (the ghost fence's two 256×256 RGB5A3 textures) | PAL Wii, USB stick (FAT32) |
| Whole-game pack | 6,859 models (99.5 MB) and 3,552 textures (80.2 MB): 180.3 MB, built in 40 s; 460 models have nothing to draw yet; 44 named textures are missing in the game itself | Maintainer's PC, vanilla profile |
| Every model on the Wii, from the pack | Browsed by holding right and with `view`: loads in 50–110 ms (73–182 KB); CPU 0.14–0.15 ms, GPU 0.49–0.64 ms, worst 0.79 ms, 0 missed; alpha-tested tree leaves draw cleanly | PAL Wii, USB stick (FAT32, 4 KB clusters) |
| Pack in the viewer | A pack of the three test models read in Dolphin: index opened, list from `pack/models.txt`, models load and draw; holding right steps through them (first step at once, then about 20 a second) | Dolphin (headless build) |
| Budget, whole game | 2,887 cells, 357,692 placed objects: 337,785 drawn, 4,166 not converted yet (creatures, NPCs, effects), 15,741 without a model. Interior memory median 1.1 MB, 90% 2.0 MB, max 4.2 MB (Old Mournhold: Temple Gardens). Exterior 3x3 memory median 2.3 MB, 90% 4.5 MB, max 7.6 MB (Raven Rock, Hirstaang Forest). Draw calls per cell median 228, 90% 608, max 2,811 (Clutter Warehouse); Balmora (-3, -2) 1,340. Triangles per cell median 29,224, 90% 55,861, max 189,135. Terrain not counted | Maintainer's PC, vanilla pack |
| Budget, 3x3 exterior neighborhoods | Draw calls median 1,705, 90% 3,048, max 4,832 (Ascadian Isles 2, -12); triangles median 262,151, 90% 376,015, max 859,768. All nine cells, before culling | Maintainer's PC, vanilla pack |
| Grid test, barrel (2 batches, 336 triangles) | 10×10 (200 lists, 33,600 triangles): CPU 0.47 ms, GPU 3.75 ms, worst 4.22 ms, 0 missed. 20×20 (800 lists, 134,400 triangles): CPU 8.12 ms, GPU 7.18 ms, worst 15.30 ms, 0 missed | PAL Wii, triangle lists (before strips) |
| Grid test, Hlaalu house `x\ex_hlaalu_b_01` (5 batches, 1,163 triangles) | 10×10 (500 lists, 116,300 triangles): CPU 0.89 ms, GPU 13.55 ms, worst 14.44 ms, 0 missed. 20×20 (2,000 lists, 465,200 triangles): CPU 37.62 ms, GPU 18.56 ms, worst 56.18 ms, 60 missed | PAL Wii, triangle lists (before strips) |
| What the grid test shows | The frame time (worst ≈ CPU + GPU wait) is 0.11–0.12 µs per triangle in all four runs, whatever the number of draw calls: about 8.5 million triangles a second with triangle lists, three vertices each. Draw calls cost the GPU nothing measurable, and about 1.5 µs of CPU each ((0.47 − 0.16) / 200, (0.89 − 0.15) / 500). When the GPU falls behind, the CPU waits for room in the 256 KB command FIFO, which is why CPU time jumps at 800 and 2,000 lists. No crash on the Wii | PAL Wii |
| Grid test in Dolphin | 100 copies of a 2-batch test model (200 lists): CPU 0.60 ms against 0.15 ms for one copy. Not the Wii's timing | Dolphin (headless build) |
| Census and Excise Office on the Wii | Everything placed right: nothing turned, tilted, or out of place. With the whole interior in view about 1.0 ms CPU and 2.6 ms GPU (reported as "2.6 cpu"; read as the GPU figure); facing a wall or corner 0.57 ms CPU and 1.6 ms GPU. More objects in view cost more, and objects out of view cost little (culling works). Dark without point lights | PAL Wii, USB stick |
| Seyda Neen exterior (`coe -2 -9`), flying far out | CPU up to about 4 ms with most of the cell's objects in view (no terrain yet) | PAL Wii |
| Whole-game pack with cells | 6,857 models, 3,550 textures, 1,324 interiors and 1,300 exteriors with 337,772 placed objects (4,179 more wait for creatures, NPCs, and effects to convert): 173.5 MB, built in 107 s, up from 37 s without cells. The cell step's rotation maths was slow in Python; rewritten, it's about 2.5 times faster on a game-sized test world (7.7 s for 338,000 objects), and `pack build` now prints the cell step's time | Maintainer's PC; container |
| Census and Excise Office with point lights | 261 objects, 103 models, 1,912 KB, loaded in 4.3 s; 26 lights. From above: 153 drawn, 108 culled, 26,464 triangles, 187 light loads; CPU 1.10 ms, GPU 3.26 ms, worst 4.36 ms. From the entrance at player height: CPU about 1.0 ms, GPU about 3.8 ms (2.6 ms before lights). Light comes from the right places | PAL Wii, USB stick |
| Balmora, Guild of Mages | 301 objects, 117 models, 2,016 KB, loaded in 4.7 s; 30 lights. 178 drawn, 123 culled, 42,286 triangles, 260 light loads; CPU 1.45 ms, GPU 5.02 ms, worst 6.47 ms. "Really nice looking" | PAL Wii, USB stick |
| Whole-game pack with lights | 179.6 MB in 90 s; the cell step 40 s (21,272 lights) | Maintainer's PC |
| Fog in a test cell | A dense fog (density 0.95) with an 800-unit view distance: the farther cubes fade into the fog color, the farthest almost fully; the background is the fog color | Dolphin (headless build) |
| Point lights in a test cell | A red and a green light by the camera tint the faces turned toward them; each is loaded once a frame (2 loads) | Dolphin (headless build) |
| Cell page with a test cell | A test "Census and Excise Office" with 7 objects (3 models, rotated, scaled, a blended one in front of a solid one): loads in under 1 ms (53 KB); 6 drawn, 1 behind the camera culled; turned and scaled as placed; faces away from the cell's light get only its ambient. Start-up: 53 MB of MEM2 free before the 16 MB cell arena | Dolphin (headless build) |
| Triangle strips, whole game | 1.56 vertices sent per triangle (3.00 as lists). Models 99.3 MB → 66.6 MB as `.gmd`; the pack 180.3 MB → 147.6 MB, built in 37–39 s. Test cube: 24 vertices for 12 triangles instead of 36, drawn and culled correctly in Dolphin | Maintainer's PC; Dolphin (headless build) |
| Grid test with strips, barrel | 10×10: CPU 0.46 ms, GPU 1.82 ms, worst 2.29 ms (was 4.22). 20×20: CPU 4.58 ms, GPU 2.97 ms, worst 7.55 ms (was 15.30), 0 missed. About 0.052 µs per triangle | PAL Wii |
| Grid test with strips, Hlaalu house | 10×10: CPU 0.89 ms, GPU 8.02 ms, worst 8.91 ms (was 14.44), 0 missed. 20×20: CPU 23.86 ms, GPU 10.19 ms, worst 34.05 ms (was 56.18), 60 missed. About 0.071 µs per triangle | PAL Wii |
| What strips show | The GPU is limited by vertices: about 0.038 µs per vertex sent (about 26 million a second), with one light and one texture. With lists (3 per triangle) that's the 0.115 µs per triangle measured before; with strips the barrel (about 1.35 vertices per triangle) and the house (about 1.85, more texture seams) fit the same rate. Models with fewer seams gain most | PAL Wii |
| Morrowind.ini import | 563 values found in the Steam Morrowind.ini, 535 typed values in all with OpenMW's defaults | Maintainer's PC |
| Install detection | `data find` found the Steam install without `--data`; the vanilla profile lists exactly Morrowind/Tribunal/Bloodmoon .esm and .bsa | Maintainer's PC (CachyOS, Steam) |
| USB storage | A FAT32 stick (formerly Ventoy) mounts in 0.07 s and holds the data folder (`Storage USB`); the SD card still mounts alongside | PAL Wii |
| Debug overlay | Toggle works and is remembered across restarts. 64 draw calls; CPU 0.19–0.20 ms, 0.25–0.26 ms with the console's text showing (back to 0.19–0.20 after `clear`) | PAL Wii |
| Keyboard driver start-up | `KEYBOARD_Init` takes under 1 ms and succeeds without a keyboard plugged in | Dolphin (headless build) |
| GameCube controller, ports 1–4 | All work | PAL Wii |
| Nunchuk and Classic Controller | Not recognized in Dolphin before the fix; recognized after it, with stick, buttons, and pointer working. The maintainer confirmed all inputs in Dolphin | Dolphin (headless build, emulated attachments; maintainer's Dolphin) |

---

## Deviations from the plans

- **Swing attacks were built during Phase 0.** soul.md calls them an optional flourish. They have a button fallback, and hardware tuning takes several rounds of testing, so starting early was worth it.
- **Cut-out textures are chosen by a rule for now:** at most 25% partly transparent texels. The mesh converter will decide per material from each model's alpha settings (Phase 2).
- **Converted textures are separate `.gtx` files, not a pack yet.** They become pack entries when the pack writer exists (Phase 2).
- **Thrust is an upward swing, not a forward push.** Morrowind's thrust is a stab; reading forward pushes reliably needs MotionPlus. Revisit if MotionPlus support is added.
- **Debug console built in Phase 1** (engine commands and a USB keyboard), ahead of Phase 7's MWScript console, at the maintainer's request. The settings file waits for the storage abstraction, so `set` lasts until exit.
- **Phase 1 order:** settings and console came before logging and storage, so swing and pointer values can be tuned on the Wii without rebuilding.
- **No loader thread yet.** Storage reads and writes block; nothing streams yet. The loader thread comes with the first streamed data (Phase 3).
- **No setting to prefer SD over USB yet.** It must be readable before the data folder is chosen, so where it lives is decided when the game data needs it.
- **The log isn't flushed on a timer** (the roadmap said periodically): flushes happen on warnings, errors, a nearly full buffer, start-up, and exit, so a quiet frame never waits on the SD card.
- **Model viewer before the rest of Phase 2:** profiles, the pack file, and the budget report come first in roadmap order, but the `.gmd` format can only be checked by drawing it on GX, so a viewer for single models (the first step of Phase 3) came early. Models are separate `.gmd` files until the pack writer exists.
- **Viewer lighting is a fixed sun** with emissive colors added to the ambient light. Morrowind's separate ambient material color isn't used yet (GX lights as material × (ambient + lights)); real lighting comes with cells.
- **Static models only:** skinned shapes, particles, and lines aren't converted; animated nodes are frozen in their rest pose, and billboards don't turn toward the camera. Extra texture slots (dark, detail, glow, decal) and the 2 textures embedded in models are skipped and reported by `mesh check`.
- **Debug text costs CPU time:** a few hundredths of a millisecond more with a lot of text on screen (each string is one draw call, plus building its quads). Fine for debug screens; the real UI's font system (Phase 6) will be measured separately.
- **Frame-rate target:** architecture.md sets a locked 30 fps in the world and 60 fps in menus. soul.md and roadmap.md don't name a number.

---

## Open questions

- Is a locked 30 fps in the world (60 in menus) the right starting target?
- The 25% cut-out limit: 1,590 alpha textures fall at or under it and 176 above it. The table has no clear natural break, so keep 25% until textures can be seen on models. The mesh converter will decide per material anyway (Phase 2).
- MotionPlus and the Nunchuk at the same time: libogc reports MotionPlus as the extension, in the same slot as the Nunchuk (`expansion_t` in `wiiuse.h`). Whether both can be read at once needs research before MotionPlus is planned, since Nunchuk players need both.
- **Pointer lag after keyboard use (seen once).** Two candidates. (1) Swing settings: a low `swing.start_g` (or changed cooldowns) makes ordinary pointer movement count as swings, and the pointer is held still during each one; a restart resets settings, which fits. (2) libogc's keyboard driver: after a keyboard is unplugged it keeps polling the stale USB handle every 10 ms, and rescans every 3 s; whether that can slow the Wii Remote's Bluetooth traffic inside IOS is unknown. If it happens again, the reports-per-second number (2 would show it as low), `changed` (1), and `keyboard off` (does it recover?) tell them apart.
- The one-second Wii Remote setup delay is a safe guess. The Nunchuk setup finished within a few frames in Dolphin; on hardware it may differ. If the attachment is ever missed on hardware, lengthen `WIIMOTE_SETUP_FRAMES`.
- **Settled: the vine trellis's colors come from the model.** Its vine has painted vertex colors from almost pure red (green 0.04, blue 0.02) to white, and its leaves vary too, with no NiVertexColorProperty, so they light ambient and diffuse, as in OpenMW. The PC preview shows the same colors. `data uses` shows no object places this model (the game uses `x\ex_common_trellis.nif`, without the vine), while the barrel is found 1,408 times in 405 cells: an unused asset, painted that way.
- **Settled: the ghost fence blends correctly.** It's drawn with alpha 0.5 and normal blending (`0x00ed`), plus emissive 0.3; a test model with an opaque quad behind a half-transparent one blends correctly in Dolphin. Against the viewer's dark background it looks like a solid light sheet. Its scrolling texture (NiUVController) isn't converted yet.
- **Reading from a big file is slowish:** about 100 ms for a model and its textures (6 reads, ~180 KB) from the 180 MB pack on USB. FatFs follows the file's cluster chain to seek, and this stick has 4 KB clusters (about 46,000 for the pack); larger clusters (`mkfs.fat -s 64`) or FatFs's fast-seek table would cut that. Cells will be stored as one block each and read in one go, so this matters less there; the Phase 4 storage benchmark should measure it.
- **Triangles, not draw calls or memory, are the constraint.** Memory fits easily (7.6 MB at most for a 3x3, before terrain). Draw calls are affordable: the busiest 3x3 (4,832) is about 7 ms of CPU, and merging static objects ("object paging" in architecture.md) can cut that later. Triangles cost about 0.06 µs each with strips (1.56 vertices each at 0.038 µs): the median 3x3 (262,000 triangles) is about 16 ms of GPU time and the busiest (860,000) about 50 ms, before any culling; Clutter Warehouse's 189,000 about 11 ms. Still to do: view-frustum culling per object (a camera sees roughly a third of the 3x3), and the fog distance and distant-cell detail (Phase 4). Proposed budget, for a 30 fps frame (33 ms) with about 20 ms of GPU time for the world: about 330,000 visible triangles, and 2,000–3,000 draw calls (3–4.5 ms of CPU). To be checked against real cells in Phase 3.
- **Loading a cell takes 4–5 seconds** (the Census office 4.3 s, the Mages Guild 4.7 s, about 2 MB each). It's a few hundred separate reads from the 180 MB pack on a USB stick with 4 KB clusters. FatFs seeks forward by following the file's cluster chain from where it is, but backward from the start of the file, and the cell reads models and textures in an order that jumps back and forth. Reading a cell's files in pack order (forward seeks only), FatFs's fast-seek table, and bigger clusters are the candidates; the Phase 4 storage benchmark should measure them, and loading screens (Phase 5) will hide what's left.
- **Fog and view distance.** Flying high over Seyda Neen already costs about 4 ms of CPU with one cell and no terrain; a 3x3 with terrain, or a view from the Orcish manor or while levitating, needs a limit on how far the Wii draws. Plan: hardware fog with a fixed, conservative distance first (Phase 3/4; stable frame times beat a longer view), and later maybe an adaptive distance that follows the frame time (parked; the maintainer's idea, from a PC mod that does this). Loading screens at doors are already planned (Phase 4: a loading screen that does useful work).
- **Settled: the GPU is limited by vertices.** Strips cut the cost per triangle by about as much as they cut the vertices sent. What's left to try if needed: better strips (1.56 vertices per triangle now; texture seams split them), and cheaper lighting per vertex (to be measured with the Phase 3 lighting-off toggle).
- **A pink box in the viewer (`x\ex_lavaspark01`):** `mesh info` shows a plain, visible box (`Box01`, 12 triangles, untextured, diffuse 1.00 0.19 0.80) beside a particle emitter ("SuperSpray"), which isn't converted yet. It isn't hidden, has no marker, and OpenMW's loader would draw it too, so the conversion is right. It's placed once in the whole game, as the static `ex_lavaspark01` in the Molag Mar Region (exterior 8, 0), a lava area, so the box most likely sits under the lava surface and only the sparks show. To see it in OpenMW: `coe 8 0`. Separately, the converter now leaves out hidden nodes that have a visibility controller, as OpenMW's loader does (they start hidden).
- **Dolphin sometimes crashed in the grid test.** With 100 copies, the headless Dolphin build crashed (segmentation fault) about 4.5 s in on three runs in a row, right after the Wii Remote's IR camera was set up, with correct frames up to then and no GX error in its log. Four later runs of the same build ran cleanly to the timeout. Most likely Dolphin's own bug (headless, frame dumping): the Wii ran the same test at 10×10 and 20×20 without trouble.
- App icon: the maintainer's placeholder is AI-generated from a fan-wiki screenshot of the game, so it stays local (`hbc/icon.png` is git-ignored and `make package` copies it). An original icon is needed before a public release.

---

## Hardware on hand

PAL Wii, GameCube controller, Wii Remote, an off-brand Wii Remote with MotionPlus built in, and a USB keyboard. A Nunchuk is on order; until it arrives, the Nunchuk and Classic Controller are tested in Dolphin.

---

## Testing requests

1. The Nunchuk on hardware once it arrives (to finish Phase 0).

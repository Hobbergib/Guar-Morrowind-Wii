# Guar: roadmap

The build order for the engine, arranged to save time. This is the project's only roadmap. [soul.md](soul.md) explains the intent, [architecture.md](architecture.md) the current design, [optimizations.md](optimizations.md) the techniques referenced here, and [status.md](status.md) what's done and measured so far.

## How this roadmap saves time

1. **Tools before features.** Logging, a debug overlay, and settings come first because every later phase gets faster with them. Debugging blind on a Wii is the single biggest time sink.
2. **Design early, build late.** Some features (plugins, saves, settings) touch data formats. Their *hooks* go in early so nothing needs reworking later, even though the full feature comes much later. See "Design now, build later" below.
3. **Vertical slices.** Each phase ends with something you can run and look at. No phase is months of invisible plumbing.
4. **Don't polish what doesn't exist yet.** No UI styling before the systems it displays work. No graphics extras before the world streams.
5. **Measure, then optimize.** Optimization techniques get pulled in when a measurement calls for them. The exceptions are the "Day one" items in `optimizations.md`.
6. **Keep a parking lot.** New ideas go into the parking lot at the bottom, not into the current phase.

Sizes are relative effort, not deadlines, at part-time pace:

| Size | Effort |
|---|---|
| **S** | days |
| **M** | 1–3 weeks |
| **L** | 1–2 months |
| **XL** | several months |

In the phase lists below, a ticked box `[x]` means done. Details of what was done are in [status.md](status.md).

---

## Design now, build later

These decisions affect data formats. Account for them from the phase listed, even though the full feature comes later.

| Decision | Hook goes in | Full feature |
|---|---|---|
| **Plugins and patches are merged offline by the converter**, using a load order: Morrowind.esm, then Tribunal and Bloodmoon, then `.esp` files and patches (such as an expansion delay patch). Changing plugins or patches means re-running the converter. *(Done: `loadorder.py` merges any load order.)* | Phase 2 | Phase 11 |
| **Vanilla by default; mods only on purpose.** See "Content policy" below. The converter never picks up extra content on its own. | Phase 2 | Phase 11 |
| **The converter is cross-platform from the first line.** It must run on Linux and Windows (macOS dropped: the maintainer's decision): `pathlib` for all paths, no shell-specific commands, and case-insensitive file lookups. Morrowind's data assumes Windows-style case-insensitivity, but Linux filesystems are case-sensitive. *(CI tests it on both.)* | Phase 1 (CI) | Phase 5b |
| **Saves store stable IDs, not pack indices.** Pack indices change whenever the load order or converter changes. Saves reference records by their original string ID (or a stable hash of it) and resolve it on load. Placed objects are identified by (content file, reference number), as the load-order merge already does. Saves also record the load order and warn if it no longer matches. | Phase 4 (world-state pool) | Phase 10 |
| **One settings registry.** Every tunable (graphics, quality of life, debug, controls) is registered in one place with its key, type, range, default, category, and whether it needs a restart. The menu and the settings file are both generated from it. | Phase 1 | Phase 6 |
| **Behavior follows OpenMW, not vanilla.** See "Behavior baseline" below. When vanilla and OpenMW differ, OpenMW's behavior is the default and the reference implementation. | Phase 2 onward | Every phase |
| **One script compiler, built twice.** OpenMW's script compiler (C++) is ported once and compiled both for the PC (a small native tool the converter calls) and for the Wii (used only by the console). Console commands are MWScript, so the console reuses the compiler and interpreter rather than being a separate system. | Phase 7 | Phase 7 |

---

## Behavior baseline: OpenMW, not vanilla

The original engine is full of bugs and broken systems. Guar matches **OpenMW's behavior**, not vanilla Morrowind's:

- **Engine bug fixes:** where OpenMW fixes an original engine bug, Guar uses the fix. OpenMW's source is the reference implementation, and the project's GPL-3.0 license allows porting it.
- **Gameplay options:** OpenMW's optional game mechanics, interface, and visual settings (the advanced settings in its launcher) become entries in Guar's settings registry, with OpenMW's defaults. Most are runtime flags, so they cost nothing to toggle and need no reconversion. Port each one as the system it affects gets built.
- **Data bug fixes:** OpenMW fixes the engine but not bugs in the game's data files. Those get fixed with community patch plugins (for example Patch for Purists) in the converter's load order.
- **Morrowind.ini fallback values:** OpenMW imports many game constants (weather, lighting, and more) from Morrowind.ini. The converter must import them the same way.
- **When in doubt:** check how OpenMW does it before reverse-engineering the original.

---

## Content policy: vanilla by default, mods only on purpose

"Vanilla" here means **content** (which data files go into the build), not engine behavior, which follows OpenMW as described above.

Many OpenMW users have lots of mods installed, and many of those (landmass expansions, high-resolution texture packs, Lua mods) won't fit or won't work on the Wii. The converter must make the safe choice automatically and make anything else a deliberate act.

**The rules:**

1. **The default build is vanilla.** With no configuration, the converter builds only the official content it finds: Morrowind.esm, plus Tribunal.esm and Bloodmoon.esm if present.
2. **Only the base game's own files by default.** Default builds read only the original `Data Files` folder and its official BSAs. Other data folders, especially the extra `data=` folders in an `openmw.cfg`, are ignored unless opted in. They can contain texture and mesh replacers that override vanilla assets even when no plugins are selected.
3. **Every non-official file is named explicitly.** No wildcards, no "include everything in this folder", no silently adopting another tool's load order. Each extra plugin, patch, or data folder appears by name in a profile.
4. **Profiles.** Named, saved load orders such as `vanilla`, `vanilla-fixes` (official content plus bug-fix patches), or `my-mods`. The pack records which profile and files built it, and the in-game Content screen shows it.
5. **Confirm before building.** Before any non-vanilla build, the converter prints a summary ("Building profile my-mods: official content + 3 extra files: …") and asks for confirmation. A `--yes` flag skips this for scripts.
6. **Fail safe, never half-build.** If a build breaks memory budgets or hits unsupported content, the converter produces no pack. It reports which file caused each problem and offers to rebuild without it.
7. **Nothing from elsewhere needs looking after.** Guar is meant to be finished one day and left playable with little more than an eye on bug reports (the maintainer's aim). So whatever the setup program fetches from other people's projects (the recommended set) is pinned to one exact version and checked file by file, so their updates can't change it; is kept once downloaded, so it works offline; and fails safe: if it can't be downloaded, or a build with it fails, the install goes on with the game alone. Nothing is ever fetched at "latest".

**Importing from OpenMW** (a convenience, never automatic): the converter can read an existing `openmw.cfg`, but only to present its content as a checklist. Official files start checked; everything else starts unchecked. Each file gets a compatibility label before the user picks:

- **Likely fine:** small plugins that change records and scripts (quest mods, bug-fix patches, balance tweaks).
- **Check budget:** mods that add large areas or many new assets (landmass mods like Tamriel Rebuilt), with an estimate of how far over budget they'd go.
- **Downscaled:** texture and mesh replacers. The converter's texture cap applies, so high-resolution packs mostly add build time and size, not quality.
- **Unsupported:** OpenMW-only content (Lua scripts, `.omwscripts`, `.omwaddon` files that rely on OpenMW-only features) and anything requiring MWSE. These can't be selected.

The user's selections are saved as a new profile.

*Rules 1–5 are implemented (`tools/converter/profiles.py`, `install.py`): the vanilla profile, saved profiles that name each extra file, and confirmation before using one. Rule 6: no pack is written when a model fails; reporting and offering to rebuild without the file come later. Rule 7: the recommended set (`tools/converter/optin.py`). Importing from OpenMW comes in Phase 11.*

---

## Phase 0: Foundation (done, apart from two controller types on hardware)

- [x] Repository, build system, CI, contributor docs, formatting
- [x] Video and GX setup, 2D drawing, widescreen-aware canvas
- [x] Input action layer: GameCube (all four ports), Wii Remote with pointer, Nunchuk, Classic Controller
- [x] Arena allocator
- [x] Converter skeleton with the BSA reader
- [x] Extras built early: Wii Remote swing attacks with button fallback, pointer look

**Done when:** the input test runs in Dolphin and on hardware with all controller types. *Tested on a PAL Wii with a Wii Remote and GameCube controllers in all four ports. The Nunchuk and Classic Controller work in Dolphin; the Nunchuk is still to test on hardware.*

---

## Phase 1: Developer tooling (M) ← nearly done

Everything here speeds up every later phase.

- [x] **Logging** (`core/log.c`, `core/logfile.c`).
  - [x] Levels (error, warn, info, debug; `log.level` setting) and categories (free-form: "storage", "settings", …).
  - [x] Writes to `guar/logs/guar.log` on whichever device holds the data, and keeps the previous run as `guar.prev.log`.
  - [x] Buffered in memory (16 KB), since per-line writes are slow on SD. Flushed on warnings and errors, when three-quarters full, after start-up, and on exit. Not on a timer, so a quiet game never pauses to write.
  - [ ] Flush from a crash handler.
  - [x] Mirrored to stdout (Dolphin's log, category OSReport) and to the debug console.
- [x] **Debug text.** A tiny built-in bitmap font (public-domain font8x8, embedded in the binary). The real font system comes in Phase 6.
- [x] **Debug overlay** (`gfx/debugoverlay.c`).
  - [x] Frame time (CPU, GPU wait, worst frame, missed refreshes) as text and a bar.
  - [x] Arena usage and high-water marks, draw call count, and active storage device. (Current cell comes with cells, Phase 4.)
  - [x] Toggled with a button combo (Z + D-pad Down, 1 + 2, ZL + ZR) or `debug.overlay`, remembered in settings.cfg.
- [ ] **Settings registry and file.** The registry described above, saved as a plain-text INI-style `settings.cfg` that can be edited on a PC. No menu yet; debug toggles can be flipped from the file or a button combo.
  - [x] Registry (`core/settings.c`): swing, pointer, look, and stick settings registered.
  - [x] Saving and loading `settings.cfg` (`core/settingsfile.c`): only changed settings are written; saved after every change from the console, through a temporary file.
- [x] **Debug console with a USB keyboard** (pulled forward from Phase 7 at the maintainer's request). Engine commands: `help`, `get`, `set`, `reset`, `clear`, so swing and pointer values can be tuned live on a Wii. Log level and overlay toggles come with those features. Phase 7 adds MWScript commands to the same console.
- [ ] **Storage abstraction** (`core/storage.c`). A Day one item from `optimizations.md`:
  - [x] mount SD and USB, and find the data folder on either
  - [x] prefer USB
  - [ ] a setting to override the preference (it has to be readable before the data folder is chosen; decide where it lives when the game data needs it)
  - [ ] read on a loader thread (comes with the first streamed data, Phase 3)
  - [x] safe saves: write a temporary file, then swap it in
- [ ] **Continuous integration.**
  - [x] Builds the Wii engine with devkitPro's Docker image.
  - [x] Runs the converter tests and PC-side engine tests on Linux, and checks formatting.
  - [x] Runs the converter tests on Windows too (macOS until it was dropped).

**Done when:** a run produces a readable log file on both SD and USB, and the overlay shows live stats. *Met on a PAL Wii (SD card, then a FAT32 USB stick).*

---

## Phase 2: Converter core (L)

- [x] ESM/ESP reader with **load-order merging** from the start. Checked byte for byte against the real Morrowind.esm, Tribunal.esm, and Bloodmoon.esm.
- [x] **Profiles** as described in "Content policy": vanilla by default, with extra files only when named explicitly. Profile files use OpenMW-style `data=` and `content=` lines, so they're familiar to OpenMW users. Patches are just more `content=` entries. Importing from an existing `openmw.cfg` comes in Phase 11. *(`guarconv profile new/show/list`, `--profile`; the pack will record the profile.)*
- [x] **Auto-detect the Morrowind install** in common Steam and GOG locations on each OS, with a manual path as the fallback. *(`guarconv data find`; Steam libraries, Flatpak and Snap, the Windows registry, GOG through Heroic, Lutris, and Wine, and openmw.cfg's data folders; `--data` overrides.)*
- [x] **Morrowind.ini fallback import**, matching what OpenMW does. *(`ini.py`, `guarconv ini`: the 573 keys OpenMW's importer copies, typed as OpenMW types them, over OpenMW's defaults. Stored in the pack once it exists.)*
- [ ] Resolve all record references to indices offline.
- [ ] **NIF reader** → flattened, quantized display lists (16-bit fixed-point positions, 8-bit normals, one display list per material).
  - [x] Reader for every record type Morrowind uses (`nif.py`, ported from OpenMW), with `mesh check` and `mesh info`.
  - [x] All of the game's models read to the last byte (`mesh check` on real data: 7,481 files, 0 failures).
  - [x] Flatten the scene graph and write display lists (`mesh.py`, `.gmd` files): static shapes, with materials, as triangle strips, in `mesh convert` and `mesh check`.
  - [ ] Skinned meshes (in batches of up to 10 bones), particles, billboards, and animated nodes.
- [x] **DDS → Wii textures** with mipmaps and a size cap: CMPR for opaque textures and cut-outs, RGB5A3 for smooth alpha. All 6,245 of the game's textures convert.
- [ ] **Pack file writer** with an index. The pack records the load order it was built from. Today's per-texture `.gtx` files become entries in it.
  - [x] Writer and engine reader (`pack.py`, `core/pack.c`): hashed, sorted index; 32-byte-aligned files; records the profile and files; never half-written. `guarconv pack build` packs every static model and its textures; the viewer reads it.
  - [x] Cells (`cells.py`, `.gcl`): every cell's placed objects with precomputed matrices and bounding spheres, interior lighting, and door entrances, plus `pack/cells.txt`.
  - [ ] The merged world records and the Morrowind.ini values go in as the engine needs them.
- [ ] **Budget report:** per-cell memory sizes, flagging anything over budget.
  - [x] Measuring (`guarconv budget`): per cell, the memory of its models and textures (and for exteriors the 3x3 around it), draw calls, and triangles, from the pack; heaviest cells, and `--budget-mb` to flag cells over a limit.
  - [ ] Budgets set from those numbers, and terrain and actors counted once they convert.
- [x] ~~**Debug pack option:** also emit line-list versions of meshes for wireframe mode (see Phase 3).~~ *Not needed: the engine builds wireframes from the display lists when asked.*

**Done when:** the converter turns a real Morrowind install into a pack file and prints a budget report.

---

## Phase 3: First rendered cell (M)

A good first step inside this phase: draw **one static model** (for example a barrel) with its texture and a fly camera, before a whole cell. *Started early, in Phase 2, as a model viewer page (`scene/modelviewer.c`), to check the `.gmd` format on GX. The barrel draws on a real Wii, with an orbit camera rather than a fly camera.*

- [x] Load and draw one interior cell (the Census and Excise Office in Seyda Neen) with a free-fly camera. *`scene/cell.c`, `scene/cellview.c`, with `coc`/`coe`; flies on a real Wii at about 1 ms CPU and 2.6 ms GPU.*
- [x] Basic TEV material setups, vertex lighting, fog. *The cell's ambient and sunlight, point lights (up to seven per object, in hardware), and hardware fog with range adjustment (interiors as OpenMW; exteriors a plain fog until weather). Flickering and pulsing lights are left for later.*
- [x] View-frustum culling per object, using each model's bounding sphere (in the `.gmd` header; the converter puts each placed object's sphere in the `.gcl`). The grid test showed the GPU's cost follows the vertices drawn, and a 3x3 exterior holds about 262,000 triangles (median), of which a camera sees roughly a third.
- [ ] GPU-safe arena resets and cache flushing (Day one items).
- [x] **First debug render toggles:** *settings `render.textures`, `render.lighting`, `render.fog`, and `render.wireframe`. Wireframe needs no debug pack: the engine makes line lists from a model's display lists the first time they're wanted, into the cell arena.*
  - **Textures off:** set TEV to pass vertex color only. Easy.
  - **Wireframe:** GX has line primitives but no "draw triangles as lines" mode, so wireframe needs separate line data. Use the debug pack's line lists, or generate lines from the index data into a debug arena at load time. Only available with debug packs.
  - **Lighting off, fog off.**

**Done when:** you can fly through the Census and Excise Office on hardware, and all debug toggles work.

---

## Phase 4: Exterior and streaming (L) (done)

- [x] Terrain rendering. *`terrain.py` writes each cell's land compactly (`.gtr`); `scene/terrain.c` builds the mesh at load and blends up to four ground textures per quad in one TEV pass, as OpenMW places them. One cell at a time for now (`coe`); no distant land.*
- [x] **Music** (pulled forward from Phase 12 at the maintainer's request, after terrain): `guarconv music build` converts the tracks with ffmpeg to IMA ADPCM (the homebrew sound libraries play only PCM, so the CPU decodes it, under 1%); the explore tracks play shuffled. Battle music and switching come with combat.
- [x] 3×3 exterior cell streaming with per-cell arenas and the loader thread. *`world/cellslots.c`: a loader thread below the main loop's priority, cancelling, and logging through a queue. Smooth on the Wii (336 cell loads in 20 minutes of flying, build c0a262b). Since then: nine 1 MB slots in MEM2 hold each cell's own data (an interior uses all of them), and models and textures load once for the whole 3×3 into a shared 18 MB asset cache (`scene/assets.c`) with its own loader thread; the camera must be 512 units past a border before the 3×3 moves. Checked in Dolphin, including a stress run with the cache shrunk to fit one 3×3, and on the Wii (build 0868bad: 90% of wanted files found cached over 23 minutes of flying, most border crossings 30–80 ms a cell). Raven Rock was too heavy to fly smoothly; `perf` and `budget --cell` found why (clipping at the far plane, all the colony's stages drawn at once). Now the world runs at 60 fps on the Wii in Vivec, Raven Rock (with a shorter view there), Seyda Neen, Ebonheart and the Bitter Coast, with an even 30 as a fail-safe. Since then: the row ahead loads before the crossing (below).*
- [x] Preloading, scaled to the drive. *The cells past the 3×3's sides the camera is heading for load into six spare slots (15 in all), early enough for the drive: twice a row's expected load time, from the measured load times, ahead of the crossing, plus a second. Heading diagonally, both sides and the corner load. Cells loaded for a way the camera didn't go stay until their slots are needed. A deviation from the plan: the measured load times replace a start-up benchmark, since they follow the drive, the pack's order and the cache as they are (`bench` still measures the drive on request). On the Wii (one row ahead, build 29bf31a): straight crossings 3 of 3 ready, diagonal ones 2 of 5, and the row flipped sides while the heading wavered. Since the fix, in Dolphin: 5 of 5 diagonally, with no flipping back and forth.*
- [x] World-state pool (the save hook: stable IDs, capped size). *Every placed object in a cell file carries its identity (creating file's place in the load order, number in it). A pool of up to 64,000 changed objects (3,256 KB of MEM2) records them disabled, deleted or moved; a change that doesn't fit is refused, with a warning at 90%; cells hide or move their objects to match; written and read back in a fixed format (`.gws`). Host-tested; checked in Dolphin with debug commands (`pick`, `disable`, `enable`, `nudge`, `unmove`, `ws save` / `ws load`). Saves themselves, and matching file names when the load order changes, are Phase 10.*
- [x] Cell load/unload logging and overlay stats. *Loads (time, reads, KB) and unloads are logged, and each crossing says how many new cells were ready; the cell page shows cells loaded and loading, the overlay the slots' memory, and a slot map (`cell.slot_map`, on): the 5 × 5 cells around the camera colored by their slots' state (shown, loaded ahead, kept, loading, queued) with the recent load time. The title says which way the camera faces.*

**Done:** *flown on the Wii on the USB stick (build 29bf31a) and the SD card (build 935b9bf, Balmora to Seyda Neen), no crash, every crossing's cells ready; arena peaks seen on the overlay (build 65432cf): the cell slots 2,762 KB of 15,360, the asset cache 12,102 KB of 18,432 (mostly files kept for later), a cell's own data 119–206 KB of its 1 MB slot.*

**Done when:** you can free-fly from Seyda Neen to Balmora with no crashes or leaks, on both SD and USB, and arena high-water marks stay within budget.

---

## Phase 5: Walking (M) — tech demo milestone

- [x] Collision (baked, simplified), player capsule, gravity, stairs. *The converter puts each model's collision triangles in its `.gmd` (OpenMW's rules: RootCollisionNode, NC, MRK, AvoidNode), with a box tree; the Wii gathers the triangles near the player each frame from the shown cells' objects and land. The player is OpenMW's: an axis-aligned box (its size from `base_anim.nif`'s "Bounding Box", as OpenMW's) moved by a port of its MovementSolver and Stepper (step 34, slopes 46°, ground offset 1, margin 0.2, stairs down 62, the 10- and 20-unit stair fixes, gravity 627), on an exact box-against-triangle sweep. (A first home-made body, an ellipsoid with a ground probe, didn't match OpenMW and was replaced.) Host-tested (floors, walls, sliding, stairs up and down, slopes, ledges, steep bumpy land, placed under a floor, a room of loose floor pieces) and checked in Dolphin. `tcl` flies. Jumping as OpenMW's (Npc::getJump, CharacterController's jump and air steering, carried as the mover's inertia). Items don't collide (OpenMW). An interior starts where OpenMW's findInteriorPosition says. Compared step by step with OpenMW's own movement code on Bullet (`tools/physref`: ledges, stairs, slopes, walls, corners, jumps, falls, at 60 and 30 fps), which found and fixed: ground exactly 62 below snapped onto instead of fallen to, placement on steep slopes, OpenMW's pushing out of geometry, fixed 60 Hz physics steps (movement had depended on the frame rate), and gravity's exact value. Not yet: swimming, moved objects crossing cells, fall damage and fatigue (no character yet).*
- [x] First-person camera; third-person optional. *The eye is OpenMW's: the first-person skeleton's head as its idle animation starts, scaled by the race's height, with the neck turning by three quarters of the view's pitch (the converter poses the skeleton; the Wii turns the head). Head bobbing as OpenMW's (on here; OpenMW's default is off). Not yet: the idle's own small movement (the Wii keeps its first pose), first-person arms and weapons (with actors and combat), and third person (optional).*
- [ ] Movement on all controller types (the action layer and pointer look already exist). *Walking uses the same stick and D-pad as flying, so every controller walks. As in OpenMW, running or walking is a switch (`input.always_run`, on until a Run button is mapped) and the stick's push scales the speed (run 252, walk 140 for a fresh character, from the game's settings); strafing is three quarters as fast. Jump: X (GameCube and Classic), C (Nunchuk). Checked on the Wii with the Nunchuk.*
- [ ] Interior/exterior transitions through doors, with a loading screen that does useful work. *Teleport doors work as OpenMW's: the converter writes each door's destination, lock and names into the cell file; the Wii finds what the view faces within OpenMW's 192 units (a ray against collision triangles, standing in for OpenMW's rendered ones), shows the door's name and "to <place>" (OpenMW's cell naming), and A goes through: OpenMW's ActionTeleport, standing where the door says, facing its way, put on the ground as World::adjustPosition does. Doors that lead nowhere swing open and shut as OpenMW's (World::activateDoor, processDoors, rotateDoor: 90 degrees a second about the hinge, stopping short of the player), kept in the world state. Locked doors say so and stay shut (no keys or lockpicks yet). The loading screen is OpenMW's (`ui/loadscreen.c`): a random splash picture from the game's Splash folder at the start (OpenMW shows them only with no game going: a new game or a loaded save), and in a game the world as it was just before the load, frozen behind a "Loading Area" box with a progress bar. Not yet: sounds, and "useful work" during the load beyond loading.*

**Done when:** you can walk from Seyda Neen to Balmora. This is the milestone to show people.

---

## Phase 5b: Install flow and release (M)

The tech demo is when other people will want to try it, so installing has to be simple by then.

**Target experience for a player:**

1. Download the Guar release for their OS.
2. Run the converter. It finds Morrowind (or asks for the folder once), asks which SD card or USB drive to use, and builds a vanilla pack. One step, no configuration.
3. Put the SD card or USB drive in the Wii and launch Guar from the Homebrew Channel.

**To get there:**

- The converter writes a complete, ready-to-run layout straight to the chosen drive: the Homebrew Channel app folder (`apps/guar/` with `boot.dol`, `meta.xml`, icon) plus the data pack. *Done (`guarconv install`): the app, the pack, and the music with ffmpeg. Not yet tried on a real card.*
- Running the converter with no arguments starts a short guided mode. Command-line flags stay for advanced users and scripts. *Done: it finds Morrowind or asks, lists the drives (warning about ones that aren't FAT32), and asks which.*
- No "install Python first": ship the converter as one self-contained executable per OS for Windows and Linux, built by CI. *Done in CI's release workflow (PyInstaller, one file; Linux and Windows; the Mac builds were dropped), with the guide in each zip; it runs on GitHub (each OS's program tried on a made-up game). Where players download it is open (the repository is private).*
- Auto-detection of the game on each OS, verified on real installs rather than trusted from documentation.
- **Clean up the repository's front page and guides** (the maintainer's request): the README and docs are written for development and read as scattered. Players get simple steps: a guide for each main Linux distribution first (Arch/CachyOS, Debian/Ubuntu, Fedora), then Windows, even where the maintainer can't test them. Developer notes move out of the player's way. *Started: the README is a short front page (what works, what doesn't, how to build), the developer notes moved unchanged to `docs/development.md`, and `docs/install.md` is the player's guide (with each OS's steps and each main distribution's ffmpeg command).*

The packaging details (PyInstaller or something else, code signing, whether the converter should become C++) are decided when this phase starts, based on what's easiest to maintain then.

**Done when:** someone on each OS can go from download to walking around Seyda Neen on their Wii by following a one-page guide.

---

## Phase 6: UI framework and settings menu (L)

- [ ] Real font system.
  - [x] The game's own bitmap font, as OpenMW uses it (the one Morrowind.ini names, from the player's data), converted into an IA4 atlas and glyph table in the pack (`fonts/default.gfn`), laid out as MyGUI does for OpenMW (bearing, advance, wrapping at spaces), with OpenMW's stand-ins for missing characters. The game's door names, messages and loading screen use it.
  - [x] The game's font colours (Morrowind.ini's `FontColor_*`) into the pack (`pack/fontcolors.txt`), read by the menus.
  - [ ] Text shadows and MyGUI's colour tags, with the interface that needs them: OpenMW shadows only the numbers on stat bars (`ProgressText`: health, magicka, fatigue, charge), so shadows come with the HUD's bars; colour tags with dialogue and books.
  - [x] A fallback for installs without the game's fonts: OpenMW's MysticCards (OFL 1.1; it replaced Pelagiad), baked offline. *Into the repository for the converter to put in the pack (`tools/converter/fallbackfonts/standin.gfn`), not into the binary: the pack always comes from the converter, and the Wii keeps one font path. The scroll font (OpenMW's DemonicLetters) waits until something draws it.*
- [x] **Interface overhaul** (the maintainer's call, ahead of the phases before it: the menus had grown inconsistent). In order: (1) windows, boxes, buttons and captions with the game's own window textures, as OpenMW's skins; (2) one layout module for sizes and spacing, nothing clipping; (3) a sturdy body font for small text, the game's font for titles and the world; (4) button icons in a style that fits (Kenney's CC0 Input Prompts, or redrawn). *Steps 1 and 3 done (`ui/uiskin.c`; the menus' font is the player's choice in Options, `ui.font`, from six, and the layouts follow its size). Step 2 done without a separate module: the main menu, Options' tabs, the loading box and the hint bar's icons size themselves from the font; the hint bar's height and the room above it are one function each (`menu_hints_height`, `menu_room_bottom` in `ui/menu.c`), which every menu uses; Options' long tabs have a scroll bar instead of "..." marks; nothing overlaps on any Options tab in the largest font. The other sizes are each window's own, mostly OpenMW's from its layouts. Step 4 (new icon pictures) is parked: see "Button icons that look like the real ones" in the parking lot.*
- [ ] Oversized Xbox-style layouts on the 640×480 canvas, focus grid, pointer support, button prompts per device.
  - [x] One focus model for every menu (`ui/focus.c`): the D-pad moves to the nearest item that way, the pointer focuses what it's over once it moves; a hint bar names each device's buttons in text.
  - [x] A main menu (Start or +): Return, Options, Guar's other pages, Exit.
  - [x] Button icons per device instead of their names (`ui/buttonicon.c`: each button's shape and color with its label, drawn from one circle texture and rectangles).
- [x] **Settings menu**, generated from the registry, with tabs (Options; done in Dolphin, the Wii to confirm, and each tab fills as its systems arrive):
  - **Graphics:** view distance and fog, water quality (off / shallow wobble / full refraction), bloom, shadows, sharp or filtered video output.
  - **Gameplay / QoL:** OpenMW's optional game mechanics and interface settings (see "Behavior baseline"), added as the systems they affect exist, plus subtitles, text size, and autosave options.
  - **Content (read-only):** the load order and patches this pack was built with. Changing them happens in the converter, not in the game.
  - **Controls:** remapping per device, pointer sensitivity and smoothing, camera turn zone and speed, stick dead zones, motion attacks on or off.
  - **Debug:** textures off, wireframe (debug packs only), lighting and fog off, debug overlay, log level, collision view.
- [ ] Settings that need a restart are marked and say so. *None needs one today: every setting applies at once (the picture width too), so there's nothing to mark yet. Add the mark with the first setting that does.*
- Converter-time options (texture size caps, which plugins are loaded) are not in-game settings. They live in the converter's config; the menu can show them as read-only information.

**Done when:** every setting in the registry is reachable from the menu with each controller type, and changes persist. *Met in Dolphin (the Wii to confirm in the next batch): Options places every setting (Debug takes any the table doesn't name); each controller's bindings (`input/input.c`) have buttons for moving, changing a setting, switching tabs and going back (a Wii Remote alone has no Default button, so a setting goes back by left and right); `settings.cfg` is saved when Options closes and read at start (`test_console.c`). Left for later phases, with what needs them: text shadows (the HUD's bars), colour tags (dialogue, books), the restart mark (the first setting that needs one), new icon pictures (parked).*

---

## Phase 7: MWScript and the console (L)

- [x] **Port OpenMW's script compiler** (C++) as a shared module, built two ways:
  - [x] OpenMW's compiler and interpreter copied unchanged into `third_party/openmw/` (with stand-ins for two OpenMW headers), passing OpenMW's own 45 MWScript tests on the PC (`make test`); both also build with devkitPPC.
  - [x] `tools/scriptc`, the PC compiler, and `guarconv scripts check`, which compiles every script in the load order as OpenMW does and reports failures.
  - [x] Bundle `scriptc` with each release's setup program (built per OS in CI, inside the program: `tools/scriptc/build.py`).
  - **On the PC**, as a small native command-line tool that the Python converter calls to compile every game script. Full speed, no Wii constraints.
  - [x] **On the Wii**, linked into the engine and used only when a console command is entered (`script/consolecompile.cpp`).
- [x] **Keep C++ contained.** Only the script module uses C++. On the Wii, its memory allocations go into a dedicated console arena that is reset after each command (`script/consolearena.cpp`), so the standard library's allocations can never fragment the main heap.
- [ ] **Interpreter** on the Wii, modeled on OpenMW's, running bytecode whose IDs the converter has already resolved to indices. Start with the functions the main quest's early scripts need.
  - [x] OpenMW's interpreter ported to C (`script/scriptvm.c`, `scriptfmt.c`), running OpenMW's own bytecode exactly as OpenMW's interpreter does (checked against it on 68 scripts in `make test`). Names stay names for now, as in OpenMW's bytecode.
  - [x] Compiled scripts and the globals in the pack; the console's `script <id>` runs one once, and `global` shows or sets a global.
  - [x] Local scripts on objects in the active cells and global scripts, run every frame (OpenMW's LocalScripts and GlobalScripts), with each object's variables kept for the game, and the start scripts.
  - [ ] The game's functions they call, system by system, the most called first (`guarconv scripts check` lists the missing ones; on the Wii, `scripts` lists those that stopped scripts). So far: Enable, Disable, GetDisabled, StartScript, StopScript, ScriptRunning, GetDistance, GetPos, GetAngle, GetStartingPos, GetStartingAngle, the moves below, GetSecondsPassed, Random, MenuMode, CellChanged, GetPCCell, GetInterior, MessageBox with buttons and GetButtonPressed; OnActivate gives 0 until activation exists; talks, quests and dispositions, and what people have, since Phase 9 (372 scripts now). *As far as Phase 7 goes: the maintainer's report (1,203 of 1,207 scripts compile; 268 call only what Guar has) shows that every function called more often is part of a later phase's system: Journal (376 scripts) and ForceGreeting are Phase 9's (done); OnDeath, StartCombat, GetDeadCount, Say and SetFight come with Phase 8's actors (AIWander, GetCurrentAIPackage, the other AI ones and SetHello have come: 277 scripts now); GetItemCount, AddItem and RemoveItem came with Phase 9's talks; Activate, Cast, AddSpell and GetHealth come with Phase 10; PlaySound, GetSoundPlaying and PlayLoopSound3DVP with Phase 12's sound effects. Each comes with its system, the most called first.*
  - [x] Game time: GameHour, Day, Month, Year and DaysPassed run at TimeScale, as OpenMW's DateTimeManager.
  - [x] Moving, turning and scaling objects and the player (SetPos, Move, MoveWorld, SetAngle, Rotate, Position, PositionCell, SetAtStart, GetScale, SetScale, ModScale), within their cells.
  - [ ] Objects crossing cells (PositionCell to another cell, moving past an exterior's edge), with the world state's Phase 10 work; RotateWorld; actors carried by what they stand on. *Creatures and people cross them now (Phases 8 and 9, `scene/strays.c`), also sent off while their own cell isn't loaded (`world/farparts.c`). Left: other objects.*
- [x] **Objects that scripts hide.** Some placed objects (quest props, like the ones by the door of the Census and Excise Office) are disabled by their scripts until a quest needs them. Until scripts run, the cell page draws every placed object, so these show (seen on the Wii in Phase 4). Raven Rock is the big case: every stage of the Bloodmoon colony is placed at once and scripts show each as the quest builds it, so Guar draws all of them (a snowy tree through the finished outpost at -25, 19, where OpenMW at the start of the game shows only forest). Its triangle count, the heaviest in the game, is inflated by this: measure it again now that scripts run (Enable and Disable work; a new game's quests haven't begun). *Measured in Dolphin (vanilla pack): Raven Rock's 3x3 places 830,782 triangles, and its scripts hide 176,247 of them, leaving 654,535 shown; the heavy-place count now counts only what's shown. Still over `view.heavy_triangles`, and Solstheim's snow shortens the view anyway. At -25, 19 only forest shows, as in OpenMW at the start of a game.*
- [ ] **Measure** the compiler's code size and per-command memory use on hardware. Code size: +593 KB of code and +124 KB of data in `guar.dol`; a line takes 1–2 KB of the console arena in Dolphin. Left: the time a line takes on the Wii.
- [ ] **Console**, ported from OpenMW's console and script extensions. Console output goes to the log as well.
  - [x] MWScript lines compiled and run as OpenMW's console does them: instructions, `set ... to`, expressions printing their values, the selected object (`pick`) and its script's variables, errors as OpenMW prints them; COC, COE and ToggleCollision as MWScript.
  - [ ] The rest of OpenMW's console: its commands that need later systems (`tgm`, `additem`, stats), and OpenMW's console-only niceties (scrolling through the selected object's info).
- [ ] **Console input on a Wii:**
  - [x] **USB keyboard:** libogc has a driver. Dolphin can emulate one, but only its Windows version reads the keys.
  - [x] **On-screen keyboard:** driven by the pointer or D-pad, from the main menu's Console (`ui/consolepad.c`, `ui/padkeys.c`).
  - [ ] **Command history and favorites:** common commands (`coc`, `tgm`, `tcl`, `player->additem`) can be picked without typing. So far: the history on 1 and 2 (L and R), and word keys for `coc "`, `coe`, `tcl`, `pick`, `player->`, `set` and `to`; `tgm` and `additem` come with their systems, and favorites of one's own aren't there yet.

Doing the console early pays for itself. `coc` jumps to any cell, `tcl` toggles noclip, and `tgm` is god mode, which makes testing every later phase much faster.

**Done when:** a few early quest scripts run correctly, and the console can teleport, toggle collision, add items, and set stats.

---

## Phase 8: Actors (XL)

Actors are the first big load on top of the world, so their costs are budgeted from the start (the 3DS port, MW3DS, measured these on a smaller console; its `spec/performance-tradeoffs.md`).

- [ ] **Before actors: the recommended opt-in set.** *The setup program offers the two optimization mods with one question (Enter for yes), downloads only the folders Guar uses from their official GitHub copies at pinned commits (about 160 MB, once; `tools/converter/optin.py`), and writes the `recommended` profile; `install --recommended` takes them without asking. Expansion Delay comes later (below).* A profile the setup program offers (saying what each part is and how big the download is; each pinned to a version; mods on purpose, as the content policy says), as the 3DS port does with its optimization mods:
  - the **Morrowind Optimization Patch** (cleaner, lighter meshes) and **Project Atlas** (texture atlases and merged meshes: fewer draw calls). Checked: of their core meshes the converter reads all but the skinned and particle ones (as the game's own): four with broken data now convert too (normals that are NaN in two of the patch's, the battle axe and a steam stack, made from their triangles; texture coordinates of -3e38 in two of Atlas's doors, clamped). *Measured with `budget` (status.md): about a quarter fewer draw calls but about a tenth more triangles, which are what the Wii is short of. The extra triangles were the converter's: it drew every level of the patch's level-of-detail nodes (its trees and lamps carry two). Now it draws the near one only. Measured again: about a quarter fewer draw calls, the same triangles, less memory; what it doesn't draw yet are effects and worn clothing, which come with their systems. The set is worth offering.* Then measure a busy town and Raven Rock with and without;
  - one plugin: **Expansion Delay**, which holds back the expansions' starts (Tribunal's Dark Brotherhood attacks, Bloodmoon's call to Solstheim) until the player is ready for them. Nothing else: the set is these three (the maintainer's decision), and OpenMW's own options below are the rest of what's offered. It comes when the expansions' quests can start (they need NPCs): as a plugin it's on Nexus, which the setup program can't download from, so ideally Guar does the same with its own small fix of the expansions' start scripts, with nothing to download. Either way it's opt-in and opt-out: a setting players can turn on or off (the setup program offers it with the rest of the set, and Options can change it later).
- [ ] **OpenMW's own game options** (`settings-default.cfg`'s `[Game]`), as Guar settings in Options with OpenMW's defaults, each coming with the system it changes: graphic herbalism (on in OpenMW: picking a plant changes the plant, no container window; Phase 10's activation and inventory), normalise race speed (off: race weight doesn't change movement speed; with actors' movement), weapon and shield sheathing, rebalanced soul gem values, followers attacking on sight, uncapped damage fatigue, swim upward correction, and the rest when their systems come.
- [ ] Skinned animation with shared base animations.
  - [x] **Skinned models drawn by the Wii's matrix palette** (`tools/converter/skin.py`, `scene/skinpose.c`): the converter keeps skinned shapes with their skeleton and weights; each distinct mix of bones and weights is one matrix the CPU blends, and the GPU moves each vertex by its own (ten a batch). The same result as OpenMW's skinning. At the bones' rest pose for now, which already draws the game's skinned placed objects (banners and flags).
  - [x] **Placed objects' own animations** (`tools/converter/anim.py`, `scene/animkeys.c`): what a model plays by itself in OpenMW (a keyframe controller under an AutoPlay node: Vivec's banners in the wind, the caves' water spouts, the Dwemer belt drive, the blight storm), posed on the Wii every frame by a clock that stops while the game is paused. A part that isn't skinned is posed as a one-bone skin. *Checked in Dolphin only (tests/game/anim.txt); the cost on the Wii is to measure.*
  - [x] The bones posed by animations (`.kf`), shared base animations loaded once. *Each skeleton's idles, walks, turns and swims are one set in the pack (`tools/converter/animset.py`, `scene/animset.c`), which its actors play each on its own clock, moved by them as OpenMW's CharacterController moves them (`scene/character.c`); attacks, hits, jumps and the other groups come with what plays them. Before that: creatures stood in their idle (`tools/converter/actors.py`, `anim.actor_animation`): every creature placed, drawn with the model OpenMW's correctActorModelPath gives, playing the idle group of its `.kf` files (bipedal ones: `xbase_anim.kf`'s) as OpenMW's CharacterController loops it, the movement root's sideways translation reset; the converter bakes the idle into the model, so every creature of a kind shares one pose (status.md's deviations). Creatures are put on the ground as OpenMW's adjustPosition does (`scene/actorsettle.c`), with their collision box, and the ones that start dead lie in their death's last pose. The player bumps into their boxes as OpenMW's actors meet (`physics/actorsweep.c`; corpses don't collide). Still to come: measuring the cost on the Wii.*
  - [ ] Animated parts' collision moving with them (OpenMW moves it; Guar's stays at rest).
- [x] NPC body-part merging at cell load (the converter could dress whole NPCs ahead, as the 3DS port does: fewer pieces to merge on the Wii). *The converter dresses them (`tools/converter/npcs.py`, `attach.py`): each distinct look one model; the pack grows to 531 MB, kept for speed: a third fewer draw calls than parts drawn separately (status.md). Dead NPCs lie in their death's last pose. Not yet: weapons, torches.*
- [ ] **Actors on budgets:** re-posed on a time budget by distance and whether they're in view, not every frame; not drawn past a distance (small pieces of them sooner). *Done: thinking, walking and posing each have a time budget, by distance (`scene/actors.c`). Left: not drawing them past a distance, if the Wii's measurements ask for it.*
- [x] AI movement along the ESM pathgrids, with update rates scaled by distance. *OpenMW's path finding over the grids and its stepping aside, ported and compared with its own code (`ai/`, `tools/airef`).*
- [ ] Basic NPC behavior: idle, wander, follow, flee. *So far: idling, wandering, travelling, following, leading and greeting the player, as OpenMW's AI does them, for scripts too (AIWander, AITravel, AIFollow, AIEscort and what they ask about); doors opened and made way for; followers come along through doors and over borders (`scene/strays.c`). What they say then is a voice (Phase 12). Fleeing comes with fighting.*
- [x] **Swimming and flying:** OpenMW's movement in water and air, for creatures and people. *The mover does all of its MovementSolver's water and flight now, and swimmers and fliers wander up and down as OpenMW's (`physics/mover.c`, `ai/pathwalk.c`). The player still walks on the bottom: that goes with drawing the water ("Basic water" in the parking lot).*
- [x] **Levelled creatures:** 7,478 of the world's placed creatures are lists (`LEVC`) from which OpenMW picks one by the player's level when their cell first loads. *The converter picks, for level 1, until the player has a level (Phase 10): 3,436 creatures and 91 people; the other 3,951 places are empty at level 1, as in OpenMW.*

**Done when:** Balmora's streets are populated, the frame rate is acceptable, and draw call counts are measured.

---

## Phase 9: Dialogue and quests (L)

- [ ] Pre-indexed dialogue (converter), the voice topics too (Hello, Idle, Attack, ...: who has a Hello line is known already, `tools/converter/greetings.py`). The load-order merge already orders responses per topic. Read from the pack when a talk opens and dropped when it ends, not kept in memory (as the 3DS port does).
  - [x] Topics, greetings, persuasion and the journal, by who can say them (`tools/converter/dialogue.py`): each answer read when it's said; what anyone can say (440 KB) and each person's own lines (1 MB) stay in memory: every talk goes through the former, and scripts ask how people feel about you.
  - [ ] The voice topics, with the voices (Phase 12).
- [ ] Dialogue window with topics, greetings, persuasion.
  - [x] OpenMW's filter, conversations and results, compared with its own code (`tools/dialref`); the window, for every controller: greetings, topics, choices, goodbye.
  - [ ] Persuasion, and the services that work by then (barter, training, travel, ... as Phase 10 brings them).
- [x] Journal.
  - [x] Quests, entries and known topics, moved on by talks and scripts, and saved with the world state (`game/journal.c`).
  - [x] Its window (`ui/journalview.c`): the entries, the quests, and what was said about topics.
- [ ] What talks give and take: the player's things (AddItem, RemoveItem, GetItemCount), guilds and fame (ModPCFacRep, PCRaiseRank, ModReputation), and people sent off while their own cell isn't loaded.
  - [x] People sent off, wherever they are.
  - [x] What people have: the player, people, creatures and containers, with the random lists, as OpenMW's ContainerStore, compared with its own code (`world/itemstore.c`, `tools/itemref`). Things' own scripts (OnActivate mostly, OnPCEquip, OnPCAdd) come with picking things up and wearing them; the window and opening containers with Phase 10.
  - [ ] Guilds and fame.
- [ ] Enough script coverage for the first main quest chain. *So far its talks, from Caius Cosades to Hasphat Antabolis and back (`tests/realgame/firstquest.txt`). Missing: joining the Blades (guilds), and picking things up (the puzzle box in Arkngthand).*

**Done when:** you can play from character creation through the first few main quest steps.

---

## Phase 10: Core game systems (XL)

- [ ] Stats, skills, leveling, character creation.
- [ ] Inventory, equipping, barter. *The inventory opens with Y on the GameCube controller (the maintainer's choice; jumping is on X).*
- [ ] Magic: casting, effects, spell menu.
- [ ] Combat. The attack input (swings, or buttons with Morrowind's direction rule, plus charge) already exists.
- [ ] **Saves:** safe writes (temp file and rename), stable IDs, load order and patch list recorded, a warning on mismatch.
- [ ] Map, inventory, magic, and stats menus in the Xbox-style four-tab layout.

**Done when:** a save made in one session loads correctly in the next, on both SD and USB.

---

## Phase 11: Expansions, plugins, and patches (L)

- [ ] **Official expansions first.** Tribunal and Bloodmoon are the best real-world test of load-order merging. *(The merge itself already handles them: see status.md.)*
- [ ] **Build-time patches, starting with an expansion delay patch.** Patches go into the converter's load order like any other plugin, so the Dark Brotherhood attacks don't start right away.
  - Switching patches mid-playthrough means rebuilding the pack. Existing saves keep working thanks to stable IDs, but the save's load-order warning will fire; that's expected.
  - Removing the patch after the attacks have started in a save won't undo them, and adding it won't either.
  - Don't commit patch files to the repo unless their licenses allow it. The converter reads them from the user's data like everything else.
- [ ] **Data bug-fix patches** (such as Patch for Purists) tested in the load order, and offered as a ready-made `vanilla-fixes` profile.
- [ ] **Third-party `.esp` support** through the converter's load order.
- [ ] **Import from OpenMW:** read an existing `openmw.cfg` and present it as a checklist with compatibility labels, as described in "Content policy". Save the result as a new profile; never build straight from it.
- [ ] **Compatibility detection:** classify files as likely fine, check budget, downscaled, or unsupported (OpenMW Lua, MWSE-dependent content).
- [ ] **Budget warnings for mods.** Large landmass mods will likely exceed memory budgets. The converter reports exactly which cells fail and by how much, instead of failing silently on the Wii.

**Done when:** Tribunal and Bloodmoon load and play, the expansion delay toggle works in a fresh save, and a small third-party `.esp` converts and runs.

---

## Phase 12: Optimization and polish (ongoing)

- [ ] Pull in techniques from `optimizations.md` as measurements call for them.
- [ ] Graphics extras:
  - environment-map lighting on armor and metal
  - EMBM for wet surfaces
  - shallow-water ground wobble
  - deep-water refraction
  - subtle bloom
  - blob shadows
- [ ] Distant land (offline LOD): a coarse, pre-lit height grid of the island with its biggest objects simplified, drawn past the loaded 3×3 (the 3DS port's `distant.py` is one way).
- [ ] **Shared models for heavy spots:** where a 3×3 is heaviest (Raven Rock, Solstheim's forests), a model placed many times in a cell (trees) kept once and drawn at each placement, as the 3DS port does.
- [ ] **Small clutter stops at a distance by its size on screen**, in tiers.
- [ ] **Sky and weather** (from the parking lot): a sky outside and in interiors that behave like exteriors, then weather; rain and storms shorten the view, as on the 3DS.
- [ ] **Sound effects** (from the parking lot): footsteps, doors, ambient sounds, scripts' sounds; sounds too faint to hear aren't started.
- [ ] Local map via EFB copy.
- [ ] Audio: voice as DSP ADPCM (music moved to Phase 4).

---

## Scope cuts

If needed, reach for these: main quest only, no spellmaking or enchanting, vanilla content only (large landmass mods won't fit the memory budget).

---

## Parking lot

New ideas go here with a one-line description. They move into a phase only when the current phase is done.

- **Heads that turn to look:** OpenMW's people turn their heads to you, and to others who pass (`Actors::updateHeadTracking`). Each skeleton's neck and head bones would turn after its animation has posed them.
- **Corpses in different deaths:** OpenMW picks a dead actor's death (death1 to death5) at random, so corpses lie in varied poses; Guar's all lie in death1. The converter could pick one per placed reference (seeded by the reference, as levelled items are), at the cost of a model for each death a look needs (Ralen Hlaalo looks right to players in OpenMW's death3).
- **Levels of detail by distance:** models with NiLODNodes (the Optimization Patch's 497) could carry every level, and the Wii pick one per object by its distance, as OpenMW does; the converter now keeps only the near level. Worth it if a measurement shows levels that switch inside the Wii's view.
- **Wii MotionPlus support (optional):** its gyroscope would tell slashes, chops, and thrusts apart much more reliably. It must stay optional, since most players don't have one. First check whether libogc can read MotionPlus and a Nunchuk at the same time (see status.md). The maintainer has a Wii Remote with MotionPlus built in for testing.
- **Drawing a bow:** like Wii Sports Resort's archery. Aim with the pointer, hold the attack button, and pull the Nunchuk back to draw; let go to shoot. Morrowind's bows already work this way (hold to draw, release to fire), so the draw length can set the shot's strength.
- **Wii mode: the weapon follows the pointer.** With motion controls, the first-person hands and weapon turn toward where the Wii Remote points, as in Red Steel and other Wii shooters and sword games, and swings are timed by the player's motion. Only for motion controls: GameCube and Classic Controller play stays close to the original game. The maintainer's view (after trying Quake Wii GX, github.com/niuus/Quake-Wii-GX): pointer aiming should be the main motion-control feature, for spells, bows, and thrown weapons, with the hands and weapon tracking the pointer; swing gestures should be an option (`input.motion_attacks` already turns them off, leaving B with Morrowind's rule: the attack type follows the movement direction), and with MotionPlus, sword swinging becomes worth having. How Quake Wii GX does it: the crosshair follows the pointer, the view turns faster the farther the pointer is from the middle, and shots and the weapon model are turned toward the crosshair (up to about 100° across and 60° up and down). Guar's pointer look already has a middle box where pointing doesn't turn (`look.box`), as in Metroid Prime 3, which suits free aiming. Its code is GPL-2.0-or-later, so it may be used under Guar's GPL-3.0 if borrowing ever makes sense (credit it).
- **Crossbows:** aim with the pointer and fire with B. That also works with the Wii Zapper, which is only a shell around a Wii Remote and Nunchuk.
- **Nunchuk flick** to cast the readied spell.
- **Shield-bash gesture.**
- **USB mouse and keyboard controls:** mouselook and WASD with a mouse in one USB port and a keyboard in the other. libogc has a USB mouse driver (`ogc/usbmouse.h`: `MOUSE_Init`, `MOUSE_GetEvent` with relative x/y, wheel, and buttons) next to the keyboard driver the console already uses. Fits the input layer's actions (soul.md), so it's another control scheme rather than new game code; needs hardware testing (whether Dolphin can emulate a USB mouse is unchecked).
- **Adaptive view distance:** move the fog and draw distance in and out to keep the frame time steady, like the PC mods that do this for Morrowind. Start with a fixed, conservative distance; consider this once fog and terrain are in and measured. *Measured since: half the distance halves Raven Rock's frame, and heavy places (Raven Rock) and snowy regions now see 3072 (Phase 4). The maintainer would like this as a fail-safe for places that stay slow, not for the spike of loading a heavy cell. A frame-rate fail-safe does that job now (`video.fallback_30`: an even 30 while 60 keeps missing), so this is only worth it if 30 isn't enough somewhere.*
- **Screenshots for players:** the debug `shot` (F12) now saves PNGs a player can copy straight off the drive (`guar/screenshots/`). Left: a button or menu entry for it, so it's a real feature rather than a console command.
- **A map before Phase 10, for testing:** the maintainer gets lost flying across the island (in the game they take the silt strider). The world map is in Phase 10 (menus) and the local map in Phase 12. A debug world map could come earlier: OpenMW draws its global map from the land's heights, which the converter already reads, so `pack build` could write one texture of the whole island and the cell page could show it with the camera's place. For now the cell page's title says which way the camera faces.
- **Logs and screenshots over Wi-Fi:** builds already go over Wi-Fi (`make run`), but the log and screenshots still come off the card. The Wii could serve them over the network (libogc's `net_init` and sockets) for a `make netlog`, so the card stays in the Wii. The maintainer's Wii is online.
- **Basic water:** a flat, tinted, blended surface at each cell's water level (sea level outside, the cell's own height inside), so coasts, harbors, and flooded interiors look right; the effects (wobble, refraction) are in Phase 12. Noticed missing in the first streaming test on the Wii.
- **Menus in the game's own style:** windows framed with the game's own border textures and backgrounds, as OpenMW draws its windows (its MyGUI skin uses Morrowind's `menu_*` textures; the maintainer's reference: the original game's inventory, stats and map windows, and the 3DS port's HUD). The converter would convert those textures into the pack and the UI would draw nine-piece frames with them.
- **Button icons that look like the real ones:** the hint bar's icons are drawn from shapes (`ui/buttonicon.c`); the maintainer would like them closer to what official games on the Wii show. Not a priority. What's wanted is the rendered look of official Wii and GameCube prompt sheets (glossy shading, a rendered, slightly compressed look), not flat icons: Kenney's free Input Prompts (CC0) and a first glossy drawing made with Pillow were both turned down. Needs pictures drawn or rendered to that standard (with a licence that allows it), then baked into the pack as one atlas. The reference sheets cover the Wii Remote, Nunchuk and GameCube controller only: the Classic Controller's buttons (a, b, x, y, +, −, L, R, ZL, ZR, its D-pad) need drawing to match, so every controller looks the same; the sizes are settled (one height, the text's line less two, inside the hint bar).
- **Message time by length:** messages ("Locked", "That place isn't in the pack") stay up 2 seconds whatever their length. OpenMW's message boxes probably scale with the text (check its `MessageBoxManager` and the `fMessageTimePerChar` game setting), so short ones would go sooner. For when the real UI's messages come (Phase 6).
- **Century Gothic large's colon:** the game's own font file (`century_gothic_big`) has its colon and semicolon swapped, so that menu font shows `;` for `:`. The converter could swap them back.

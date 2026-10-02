# Guar: status

A short, current snapshot: what's done, what's been measured, where the code differs from the plans, and what needs deciding. Update it after every work session that changes something (see "Reporting back" in [optimizations.md](optimizations.md)). The phases are in [roadmap.md](roadmap.md).

**Current phase:** Phase 1 (developer tooling) is done apart from two deferred pieces: the loader thread and the SD/USB preference setting (both wait for game data), plus a crash-handler log flush. Phase 2, the converter core, has started: the NIF reader reads every model in the game. Its goal is the first Morrowind model on screen. Phase 0 is done apart from testing the Nunchuk on hardware (it works in Dolphin). Parts of Phase 2 (ESM merge, textures) were built early. Motion controls are parked at "good enough" until MotionPlus support.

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
- Tools for testing on real data without sharing files: `esm check`, `plugins merge`, `texture check`, `texture preview`, `mesh check`, `mesh info`.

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
| Debug overlay | Toggle works and is remembered across restarts. 64 draw calls; CPU 0.19–0.20 ms, 0.25–0.26 ms with the console's text showing (back to 0.19–0.20 after `clear`) | PAL Wii |
| Keyboard driver start-up | `KEYBOARD_Init` takes under 1 ms and succeeds without a keyboard plugged in | Dolphin (headless build) |
| GameCube controller, ports 1–4 | All work | PAL Wii |
| Nunchuk and Classic Controller | Not recognized in Dolphin before the fix; recognized after it, with stick, buttons, and pointer working. The maintainer confirmed all inputs in Dolphin | Dolphin (headless build, emulated attachments; maintainer's Dolphin) |

---

## Deviations from the plans

- **Content policy isn't implemented yet.** `plugins merge --openmw-cfg` uses the file's load order directly, and data lookups use every `.bsa` and `data=` folder. That's fine for development tools; Phase 2 profiles replace it.
- **Swing attacks were built during Phase 0.** soul.md calls them an optional flourish. They have a button fallback, and hardware tuning takes several rounds of testing, so starting early was worth it.
- **Cut-out textures are chosen by a rule for now:** at most 25% partly transparent texels. The mesh converter will decide per material from each model's alpha settings (Phase 2).
- **Converted textures are separate `.gtx` files, not a pack yet.** They become pack entries when the pack writer exists (Phase 2).
- **Thrust is an upward swing, not a forward push.** Morrowind's thrust is a stab; reading forward pushes reliably needs MotionPlus. Revisit if MotionPlus support is added.
- **Debug console built in Phase 1** (engine commands and a USB keyboard), ahead of Phase 7's MWScript console, at the maintainer's request. The settings file waits for the storage abstraction, so `set` lasts until exit.
- **Phase 1 order:** settings and console came before logging and storage, so swing and pointer values can be tuned on the Wii without rebuilding.
- **No loader thread yet.** Storage reads and writes block; nothing streams yet. The loader thread comes with the first streamed data (Phase 3).
- **No setting to prefer SD over USB yet.** It must be readable before the data folder is chosen, so where it lives is decided when the game data needs it.
- **The log isn't flushed on a timer** (the roadmap said periodically): flushes happen on warnings, errors, a nearly full buffer, start-up, and exit, so a quiet frame never waits on the SD card.
- **Frame-rate target:** architecture.md sets a locked 30 fps in the world and 60 fps in menus. soul.md and roadmap.md don't name a number.

---

## Open questions

- Is a locked 30 fps in the world (60 in menus) the right starting target?
- The 25% cut-out limit: 1,590 alpha textures fall at or under it and 176 above it. The table has no clear natural break, so keep 25% until textures can be seen on models. The mesh converter will decide per material anyway (Phase 2).
- MotionPlus and the Nunchuk at the same time: libogc reports MotionPlus as the extension, in the same slot as the Nunchuk (`expansion_t` in `wiiuse.h`). Whether both can be read at once needs research before MotionPlus is planned, since Nunchuk players need both.
- **Pointer lag after keyboard use (seen once).** Two candidates. (1) Swing settings: a low `swing.start_g` (or changed cooldowns) makes ordinary pointer movement count as swings, and the pointer is held still during each one; a restart resets settings, which fits. (2) libogc's keyboard driver: after a keyboard is unplugged it keeps polling the stale USB handle every 10 ms, and rescans every 3 s; whether that can slow the Wii Remote's Bluetooth traffic inside IOS is unknown. If it happens again, the reports-per-second number (2 would show it as low), `changed` (1), and `keyboard off` (does it recover?) tell them apart.
- The one-second Wii Remote setup delay is a safe guess. The Nunchuk setup finished within a few frames in Dolphin; on hardware it may differ. If the attachment is ever missed on hardware, lengthen `WIIMOTE_SETUP_FRAMES`.
- App icon: the maintainer's placeholder is AI-generated from a fan-wiki screenshot of the game, so it stays local (`hbc/icon.png` is git-ignored and `make package` copies it). An original icon is needed before a public release.

---

## Hardware on hand

PAL Wii, GameCube controller, Wii Remote, an off-brand Wii Remote with MotionPlus built in, and a USB keyboard. A Nunchuk is on order; until it arrives, the Nunchuk and Classic Controller are tested in Dolphin.

---

## Testing requests

1. A USB drive with a FAT32 first partition and a `guar` folder: the overlay should say `Storage USB`.
2. The Nunchuk on hardware once it arrives (to finish Phase 0).

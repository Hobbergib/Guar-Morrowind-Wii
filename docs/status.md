# Guar: status

A short, current snapshot: what's done, what's been measured, where the code differs from the plans, and what needs deciding. Update it after every work session that changes something (see "Reporting back" in [optimizations.md](optimizations.md)). The phases are in [roadmap.md](roadmap.md).

**Current phase:** Phase 0 is done apart from testing the Nunchuk and Classic Controller on hardware. Phase 1 (developer tooling) is next. Parts of Phase 2 (ESM merge, textures) were built early.

---

## Done

**Engine (runs in Dolphin and on a PAL Wii):**
- Video and GX setup; 2D drawing on a 640×480, widescreen-aware canvas.
- Input action layer:
  - GameCube controllers in all four ports.
  - Wii Remote alone, with Nunchuk, or with a Classic Controller.
  - The last-used device decides what's shown.
- **Pointer:** smoothing and a jitter dead zone. Near the edges it keeps tracking past the screen (using libogc's smoothed IR position) and holds its position through short dropouts. Pointer-look turns at full speed past an edge.
- **Wii Remote swings** become slash, chop, or thrust, measured against gravity so remote tilt doesn't matter. A lower threshold for thrusts, a wind-up (pull-back) before a thrust isn't taken as the attack, and every device has a button attack with Morrowind's direction rule. Swing logic is tested on a PC (`tests/host/`).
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
- Tools for testing on real data without sharing files: `esm check`, `plugins merge`, `texture check`, `texture preview`.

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
| All textures | 6,245 converted, 0 failures, 40–50 s | Maintainer's PC, all three BSAs |
| Texture memory | 147.5 MB as DDS → 195.6 MB (first version) → 173.5 MB (opaque DXT3/5 as CMPR) → *pending* (soft-edged cut-outs as CMPR) | Whole game; the Wii only ever holds what nearby cells use |
| Light thrust | Forward push +1.25 g → thrust, 32% strength | PAL Wii, Wii Remote |
| Forceful thrust | Measured push −2.43 g (the pull-back), strongest motion +3.34 g forward → came out as a chop. Fixed by wind-up handling; retest pending | PAL Wii, Wii Remote |

---

## Deviations from the plans

- **Content policy isn't implemented yet.** `plugins merge --openmw-cfg` uses the file's load order directly, and data lookups use every `.bsa` and `data=` folder. That's fine for development tools; Phase 2 profiles replace it.
- **CI tests the converter on Linux only.** The roadmap wants Windows and macOS too (Phase 1).
- **Swing attacks were built during Phase 0.** soul.md calls them an optional flourish. They have a button fallback, and hardware tuning takes several rounds of testing, so starting early was worth it.
- **Cut-out textures are chosen by a rule for now:** at most 25% partly transparent texels. The mesh converter will decide per material from each model's alpha settings (Phase 2).
- **Converted textures are separate `.gtx` files, not a pack yet.** They become pack entries when the pack writer exists (Phase 2).
- **Frame-rate target:** architecture.md sets a locked 30 fps in the world and 60 fps in menus. soul.md and roadmap.md don't name a number.

---

## Open questions

- Is a locked 30 fps in the world (60 in menus) the right starting target?
- The 25% cut-out limit: the next `texture check` shows how partly transparent texels are spread, to confirm or adjust it.

---

## Testing requests

1. `texture check` on the full game (new totals and the partly-transparent table).
2. Swings on hardware: strong thrusts with a pull-back first, slashes and chops, and slow movements (no false attacks).
3. GameCube controller in ports 2–4.
4. Nunchuk and Classic Controller on hardware (to finish Phase 0).

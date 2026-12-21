# Guar: optimization playbook

Companion to [soul.md](soul.md), which covers what the project is and its core design. This file collects optimization techniques for when you need them: what each one is, where it comes from, and roughly when it pays off. [roadmap.md](roadmap.md) says when each phase happens.

**Don't implement these speculatively.** Build the straightforward version first, measure, then reach for the technique that targets the measured bottleneck. The exceptions are the items marked **Day one**, which are cheap to design in and painful to retrofit.

Tags:

- **Proven**: used in shipped games or existing homebrew.
- **Adapted**: a known technique applied to this project in a new way.
- **Experimental**: theoretically possible, not known to have been done. Research before committing.

Where something is already in the code, it says so in *italics*.

---

## Hard requirement: storage-agnostic loading

The game must work well whether the player keeps data on an **SD card or a USB drive**. Neither is a second-class citizen.

- **Day one: storage abstraction.** All file access goes through one module. At startup, mount both the SD and USB devices (libfat/libogc), look for the Guar data folder on each, and use whichever has it. If both do, prefer USB (it's generally faster), with a user setting to override. *Planned for Phase 1.*
- **Day one: never block the main thread on I/O.** All streaming reads happen on a low-priority loader thread.
- **Budget for the slower device.** The Wii's SD slot is widely known to be slow (Nintendont's docs call it out and recommend a USB SD reader or hard drive instead). Streaming distances, preload timing, and cell sizes should be designed so SD is smooth, and USB simply gets headroom.
- **Measure at startup.** Run a quick benchmark on first launch (read a few MB from the pack file, time it) and scale how aggressively cells preload to the result. Store the result in settings so later launches skip it.
- **One big pack file with its own index.** Don't ship thousands of small files. FAT directory lookups and small scattered reads are slow on both devices. The converter writes one (or a few) large pack files; the engine reads a small index at startup and then loads each cell with a single large sequential read. Align blobs to the sector size. *Today's per-texture `.gtx` files (see formats.md) are the format of the texture entries that will go inside the pack.*
- **Tune the FAT cache.** libfat's read-ahead and cache settings matter a lot. Old homebrew (ftpii, 2008) reported roughly 3× faster reads just from enabling read-ahead caching. Current numbers will differ, but the lesson holds: benchmark cache page counts and sizes on both SD and USB. *Today: 16 pages of 32 KB per drive (libogc's default was 4), and reads in pack order, because FatFs seeks backward from the start of the file. 4 KB pages made loads a third slower: FatFs reads a cluster at a time, and on a drive with small clusters the cache page is the real read size. The `bench` console command measures a drive (see status.md).*
- **Read the pack's sectors directly.** On the maintainer's USB stick a read costs about 3 ms per USB command plus 0.06 ms per KB (`bench`), and a cell's ~220 files cost about 9.7 ms each through libfat (a 32 KB cache page per file, plus walking the FAT). Mapping the pack's clusters once (a small read-only FAT reader over the drive's raw sectors, or the pack written contiguously) and reading each file's sectors in one command would make a 2 MB cell about 0.8 s instead of 2.1 s. Measure again with streaming first: background loading may make it unnecessary.
- **Order the pack by where files are used.** The pack keeps files in name-hash order, so a cell's files are scattered across it. Writing data in the order cells first use it (exteriors walked spatially) would put most of a cell's files next to each other, so one cache page or one read serves several. The index stays sorted by hash, so the engine doesn't change.
- **USB 2.0 needs the right IOS.** USB 2.0 speeds depend on the IOS the app runs under (Snes9x GX, for example, notes USB 2.0 support via IOS58). Check which IOS the app actually runs under when launched from the Homebrew Channel.
- **Expect flaky USB flash drives.** Nintendont's docs note USB flash drives are known to be problematic. Test with several drives, and handle read errors and device removal gracefully rather than crashing.
- **Safe saves.** Write saves to a temporary file, then rename it over the old one, so pulling the device or losing power mid-save can't corrupt the only copy.
- **Compression: measure, don't assume.** Whether fast decompression (LZ4-style) beats raw reads depends on device speed versus CPU cost, and the answer may differ between SD and USB. Support both in the pack format and decide per device if needed.

---

## Memory safety

- **Day one — Proven: never free memory the GPU may still be reading.** When a cell unloads, the GPU may still be drawing the previous frame from its display lists. CavEX's source explicitly warns about this. Delay arena resets by at least one frame, or wait on a draw-sync token. Symptom if wrong: random corrupted geometry, often only on hardware. *Not relevant yet: nothing is streamed or unloaded so far.*
- **Day one — Proven: cache flush discipline.** Anything the CPU writes that the GPU reads (display lists, textures loaded from storage) needs `DCFlushRange` and 32-byte alignment. Bake this into the arena and loader code. Classic "works in Dolphin, breaks on hardware" bug. *Applied to the one GPU resource so far, the debug font texture (`gfx/debugtext.c`); `.gtx` files keep texel data 32-byte aligned.*
- **Proven: interiors as memory reset points.** Entering an interior is the natural moment to drop most exterior cell slots. The interior needs far less memory, and the exterior can stream back in when the player walks out.

---

## Loading and streaming

- **Proven (Xbox): heavy work during loading screens.** Players already expect loads at doors. Use that time for expensive jobs: generating the local map (EFB copy), decompressing the next cell, resetting arenas.
- **Adapted (OpenMW): preload door destinations.** OpenMW can preload interiors behind nearby doors. The Wii version: when the player approaches a door, start streaming the interior's first-needed data (geometry near the entrance, collision) in the background. Many door loads become near-instant.
- **Adapted (OpenMW): configurable active grid.** Fully simulate only the player's current cell and partially simulate its neighbors, or shrink the grid, as a memory and CPU lever.
- **Proven (Xbox): start with the Xbox's cuts.** Shorter view distance and heavier fog were acceptable to players in 2002. Start there; claw back distance only if the budget allows.

---

## CPU

Ranked roughly by expected payoff.

- **Adapted: resolve IDs offline.** The original engine looks up many things by string ID at runtime. The converter resolves every script, dialogue, and record reference to a direct index. Likely a major win for MWScript.
- **Adapted: pre-indexed dialogue.** Morrowind picks the first dialogue response whose conditions all pass, scanning long lists. The converter indexes responses by speaker ID, race, and faction, so the Wii only checks a handful.
- **Proven: distance-scaled update rates.** Nearby actors update AI and animation every frame; distant ones at 10–15 Hz, spread round-robin across frames so the cost stays even.
- **Proven: paired singles.** Broadway has a 2-wide SIMD float unit, exposed by libogc. Skinning, animation blending, and matrix math can run close to 2× faster. Use it once profiling shows CPU-bound math.
- **Proven (commercial), rare in homebrew: locked cache scratchpad.** Part of the L1 data cache can be locked as a 16 KB fast scratchpad, with DMA to and from main memory (`LCEnable`, `LCLoadData`; check the libogc headers before use). Candidates: animation keyframe decoding, collision inner loops.

---

## Rendering

### Draw calls and geometry

- **Proven (GameCube practice): clip only what crosses the view's edges.** The GPU's clipping is expensive: in Raven Rock it was 20.7 ms of a 29.6 ms frame (`perf`'s "no clipping"). *Done: `GX_SetClipMode` off for objects and land chunks wholly inside the view (the culling sphere test against all six planes), on for the rest; outside, the far plane sits past the end of the fog so objects across the view distance needn't be clipped.*
- **Measured: clipping costs at the far plane.** Vivec's cantons are a few huge meshes that almost always cross an edge, so per-object clipping still cost 2.6–7.6 ms there. A guard band (clip only what reaches past twice the view's sides; the GPU's scissor coordinates start 342 pixels off screen) cut the triangles clipped by 16–18 points and saved nothing, not 0.1 ms. Moving the far plane 16384 further out saved as much as no clipping at all (−5.0 ms against −5.2, −4.9 against −5.0, −3.6 against −3.8), with a third of the triangles still crossing the near plane: the near plane and the sides cost next to nothing, triangles crossing the far plane a lot. *Done: the far plane is the view distance plus twice the biggest bounding sphere shown, so nothing drawn crosses it (objects are culled once wholly past the view distance). Raven Rock's earlier fix had moved the far plane out of the fog too, which is likely why it worked.*
- **Proven (common GX practice): skip redundant state.** Each batch now sets its whole GX state (vertex descriptor, channel, TEV, texture, blend, depth, cull) even when the previous batch used the same. Remembering the last values and only sending changes shrinks the command stream, which the GPU has to read and which fills the 256 KB FIFO in busy scenes (the Seyda Neen exterior: 771 display lists, the CPU waiting for FIFO room). Sorting a cell's objects by material would make more of them repeats.
- **Proven (GameCube practice): triangle strips.** GX has no cache of transformed vertices, so it transforms and lights every vertex in a display list; triangle lists send three per triangle, strips about one. *Done in the converter, after the grid test on the Wii showed the GPU's frame time follows triangle count (about 0.12 µs per triangle with lists) and barely notices draw calls. Result: 1.56 vertices per triangle over the whole game, and the grid test 1.6–2 times faster on the Wii.*
- **Adapted: merge NPC body parts.** Morrowind NPCs are assembled from separate parts (head, hair, chest, hands, armor pieces). Merge them into one skinned mesh at cell load, into the cell's arena. Big draw-call savings in crowds (Balmora, Vivec).
- **Proven: shared animations.** All humanoid NPCs share the same base animation files. Load them once into a permanent pool, never per NPC.
- **Experimental: precomputed visibility for interiors.** Quake-style potentially visible sets computed offline. Interiors are enclosed rooms and corridors, so each room draws only the rooms visible from it. Could be a big win in Vivec cantons and Daedric ruins.
- **Adapted: impostors.** Pre-render distant NPCs and trees as sprites from several angles offline; swap them in past a distance threshold.

### Textures

- **Adapted: compress everything the GPU can read compressed.** *Done in the converter:* DXT1, opaque DXT3/5, and alpha-tested cut-outs become CMPR at 4 bits per texel; only smooth alpha uses 16-bit RGB5A3. Later, the mesh converter will know from each model's alpha settings whether a texture is alpha-tested or blended, and can choose per material.

### Lighting and materials

- **Measured: point lights cost per vertex, per light.** In Vivec, 5–7.5 ms of a 17–23 ms frame (`perf`'s "no point lights"), against nothing in Raven Rock: the transform unit lights every vertex once for each light on its object, and a canton's huge meshes reach many lamps (up to 7 slots). *`render.max_point_lights` (3 since the maintainer couldn't tell 2, 3, 4 and 7 apart in Vivec) caps them per object, keeping each object's strongest (the converter's measure, at its sphere's nearest point); `perf` measures 2: 3.6–5.8 ms saved in Vivec, at 1.4 lights a triangle instead of 3.6–4.1.* Splitting the cantons would give each piece only the lamps near it, at no cost in looks.
- **Adapted: baked static lighting.** Bake fixed interior lights into vertex colors offline, freeing the 8 hardware lights for dynamic sources (the player's torch, spells). Flickering, pulsing, or scripted lights stay dynamic.
- **Proven (Wii-era commercial practice): environment-map lighting.** Use the view-space normal's x and y as texture coordinates into a small lighting texture that encodes rim light, specular highlight, and gloss. One texture lookup gives convincing shine. With many lights, render small highlight spots into a per-object texture, so the object gets effectively unlimited specular highlights for the cost of one lookup. Morrowind uses: glass, ebony, and Daedric armor, metal weapons, wet surfaces.
- **Proven: environment-mapped bump mapping (EMBM).** GameCube and Wii games like Twilight Princess and Mario Galaxy used indirect texturing for bumpy, wet-looking surfaces with specular shine. Morrowind uses: wet cave walls, Bitter Coast rocks, Dwemer metal. Use it sparingly; it costs TEV stages.

### Water

- **Proven (Mario Galaxy): wobble the ground, not the water.** For shallow water, Mario Galaxy doesn't refract the scene through the water surface at all: it distorts the ground underneath instead. This needs no EFB copy and has none of the usual refraction artifacts (objects in front of the water bleeding into the refraction). It only works when the water is shallow. Morrowind uses: Bitter Coast marshes, puddles, shallow shorelines. Use the full EFB-copy refraction only for deep water, or skip refraction there entirely.

### Quality tiers

- **Proven (fCavEX): compile-time quality flags.** fCavEX has a build flag that swaps transparent, animated liquids for opaque, static ones, for a noticeable performance gain on weak GPUs. Guar gets build flags and converter options for water quality, fog distance, texture caps, and effects, so performance can be A/B tested quickly. *The texture cap exists: `guarconv texture --max-size`.*

---

## Research ideas (not planned)

Interesting, but unproven or costly enough that they shouldn't shape any plan. Revisit only if profiling late in the project points at the problem they solve.

- **Experimental: audio DSP offloading.** Homebrew has run custom microcode on the audio DSP. It could in theory handle audio mixing or decompression.
- **Experimental: terrain horizon occlusion.** Vvardenfell is mountainous. The converter could precompute, per cell, which distant cells are always hidden behind terrain, and skip drawing them.

---

## Priority shortlist

If starting on optimization today, in this order:

1. Storage abstraction and a single pack file (Day one)
2. GPU-safe arena resets and cache flushing (Day one)
3. Resolve IDs offline
4. Precomputed interior visibility (experimental: prototype on one canton first)
5. NPC body-part merging
6. Door-destination preloading
7. Baked static lighting

Everything else waits until profiling points at it.

---

## Measurements to take

1. **Frame time on hardware for every new feature.** *The frame-time graph exists: CPU time and GPU wait for the last two seconds of frames, their min, average and max, and missed refreshes.*
2. **Storage throughput on SD and USB:**
   - one large file versus many small files
   - different FAT cache settings
   - compressed versus raw

   Test several USB drives, including a USB hard drive and a USB SD reader.
3. **GPU in-flight corruption check:** free a cell's arena immediately after drawing, and check whether it corrupts geometry on hardware but not in Dolphin. This confirms whether the one-frame delay is needed.
4. **Draw call counts** in Balmora or Vivec once NPCs exist, before and after body-part merging.
5. **CPU versus GPU frame time**, measured in Dolphin and on hardware, before reaching for paired singles or locked cache.
6. **Where a heavy place's frame goes**, before choosing a cut: `perf` on the Wii (the same view without point lights, lighting, textures, land, objects' triangles, or objects, and at half the view distance, plus the GPU's counters), and `guarconv budget --cell X Y` on the PC (the models behind its triangles). First for Raven Rock, the heaviest 3x3 in the game.

---

## Reporting back

When a work session changes anything covered here or in `soul.md`, update [status.md](status.md) with:

- **Done**: what was implemented, and which technique from this file it used
- **Measured**: numbers with conditions (device, SD or USB, Dolphin or hardware, which cell)
- **Deviations**: anywhere the code now differs from `soul.md`, `roadmap.md`, or this file, and why
- **Open questions**: decisions that need the maintainer

Keep it short and current. It's the file that gets carried back into planning conversations. Put any testing or verification requests for the maintainer in one consolidated list at the end, not scattered through the text.

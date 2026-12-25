/*
 * assets.h - the shared asset cache: converted models (.gmd), textures
 * (.gtx) and actors' animation sets (.gan), each loaded once for everything
 * that uses it (the cells of the 3x3, an interior, the model viewer), in one
 * MEM2 region.
 *
 * Users take references: assets_want_model() or assets_want_texture(), and
 * assets_release() when nothing draws it any more. A model holds
 * references to its textures and its animation set. A file nobody uses stays cached until its
 * room is needed, the least recently released first, so going back to a
 * cell finds most of its files still there.
 *
 * Loading: the cache's loader thread reads every file that's wanted,
 * models first (their animation sets and textures come next), each kind in pack order from
 * where the last read was (FatFs seeks backward from the start of the
 * pack: core/gamedata.h). Users wait until assets_complete() before
 * drawing. The thread is above the cell loader's priority, so it reads the
 * next file while the cell loader builds land, and below the music's and
 * the main loop's. It touches no GX state.
 *
 * Room: first fit (core/blockalloc.h). Unused files go first, oldest first;
 * when enough room is free but in pieces, the main loop slides files
 * together at the start of a frame, while the GPU is idle, a step at a time
 * (assets_maintain()). A file being read can't move or be evicted.
 *
 * Drawing takes no lock: what's drawn is referenced, so it isn't evicted,
 * and only the main loop moves files. assets_maintain() drops the GPU's
 * caches whenever new data may sit where old data was, and a file only
 * counts as complete after that.
 *
 * Memory: the region (ASSETS_REGION_SIZE) from MEM2 once at start-up; the
 * table of ASSETS_MAX entries (about 170 bytes each) and the loader's stack
 * in .bss.
 */
#ifndef GUAR_SCENE_ASSETS_H
#define GUAR_SCENE_ASSETS_H

#include <gccore.h>

#include "core/arena.h"
#include "scene/model.h"

#define ASSETS_REGION_SIZE (18 * 1024 * 1024)
#define ASSETS_MAX         2048

/* Takes the region and starts the loader. Call after gamedata_init() and
 * logfile_init_threads(), on the main thread. */
void assets_init(void);

/* A reference to a model or texture by its name in the data folder
 * ("meshes/o/barrel.gmd", "textures/tx_wood.gtx"), loaded in the
 * background if it isn't yet. user names what wants it, for the log (a
 * missing file is logged when it's first wanted). ASSET_NONE if the table
 * is full. Any thread. */
AssetId assets_want_model(const char *name, const char *user);
AssetId assets_want_texture(const char *name, const char *user);

/* Drops a reference (ASSET_NONE is ignored). Only once nothing draws it:
 * on the main loop, before drawing, or for something never shown. */
void assets_release(AssetId id);

/* Releases each and sets it to ASSET_NONE. */
void assets_release_all(AssetId *ids, int count);

/* True once a model, its textures and its animation set, or a texture, are ready to draw or
 * have failed: nothing left waiting or being read. ASSET_NONE counts as
 * complete. */
bool assets_complete(AssetId id);
bool assets_all_complete(const AssetId *ids, int count);

/* The model, once loaded; NULL while waiting, or if it failed. */
const Model *assets_model(AssetId id);

/* The texture object (a copy, so drawing can change its wrap mode), once
 * ready to draw: false while waiting, or if it failed. repeats: GX can
 * repeat it (power-of-two sizes). */
bool assets_texture(AssetId id, GXTexObj *obj, bool *repeats);

/* An animation set (a model's set_id), once loaded; else NULL. */
const AnimSet *assets_animset(AssetId id);

/* True if it failed to load (missing, damaged, or no room), or is
 * ASSET_NONE. */
bool assets_failed(AssetId id);

/* How many of a loaded model's textures failed. */
int assets_missing_textures(AssetId model);

/* Memory a model's file, its textures and its animation set use (or a
 * texture's). */
u32 assets_bytes(AssetId id);

/* The name's hash (core/pack.h), as a key for things made from a model. */
u64 assets_key(AssetId id);

/* Running totals, for load statistics: subtract an earlier copy. */
typedef struct AssetStats {
    u32 wants;        /* references taken */
    u32 cached;       /* ...that found the file loaded or on its way */
    u32 reads;        /* files read */
    u32 bytes;        /* ...and their size */
    u32 microseconds; /* waiting for reads */
    u32 evictions;
    u32 failures;
} AssetStats;

AssetStats assets_stats(void);

/* Files wanted and not read yet (or being read): for the loading screen's
 * progress bar. */
int assets_waiting(void);

/* Main loop, once a frame before anything draws (the GPU is idle): a step
 * of sliding files together if the loader needs room, and the GPU's caches
 * dropped if new data arrived. */
void assets_maintain(void);

/* Every loaded file checked against its checksum (memcheck command), with
 * the result in the console and the log: how many changed. */
int assets_memcheck(void);

/* The region as one arena, for the debug overlay. */
const Arena *assets_summary(void);

/* Stops the loader (it gives up waiting for room). Call after the cell
 * loader has stopped, before closing the pack. */
void assets_shutdown(void);

/* Writes what the cache holds, and its work since start-up, to the log
 * (and the console): the "assets" command, also run at exit. */
void assets_report(void);

#endif

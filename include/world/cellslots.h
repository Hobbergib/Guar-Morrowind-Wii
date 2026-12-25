/*
 * cellslots.h - cells loaded in the background into fixed memory slots.
 *
 * Exterior cells stream in a 3x3 around the player (docs/soul.md), plus
 * the cells ahead when the camera is heading past it (cellview.c): each
 * loaded cell has a slot, an arena of CELLSLOTS_SLOT_SIZE in one MEM2
 * region for its cell file, its land and the land's mesh, so a cell is
 * freed by resetting its arena and memory never fragments. Models and
 * textures, which cells share, are in the shared asset cache
 * (scene/assets.h): a slot holds references to them while it's loaded. An
 * interior uses the whole region as one arena, so the exteriors are
 * unloaded first (and the other way round).
 *
 * A loader thread, at a lower priority than the main loop (it runs while
 * the main loop waits for the GPU or the next frame), loads queued cells:
 * the cell file, which asks the asset cache for its models, then the land,
 * whose mesh it builds while the cache reads models; then it waits until
 * the cache has every model and texture, and reads the compiled scripts
 * the cell's objects run (script/scriptstage.h). It doesn't touch GX. The main
 * loop calls cellslots_update() once a frame, before drawing: a cell that
 * finished loading is logged, the GPU's caches are dropped
 * (model_forget_gpu_caches()), and it's shown from then on. Unloading a
 * cell that's still loading cancels it; the slot is free once the loader
 * lets go of it.
 *
 * After the cells' slots come small ones for actors away from their own cell
 * (scene/strays.h): each such actor is a cell of one object, so whatever
 * goes through the shown cells finds it. They're the main loop's alone, and
 * only counted while they're in use.
 *
 * Memory: the region (CELLSLOTS_SLOTS x CELLSLOTS_SLOT_SIZE) and the strays'
 * arenas (CELLSLOTS_STRAYS x CELLSLOTS_STRAY_SIZE: a pose is 20 KB at most)
 * from MEM2 once at start-up; the slot table in .bss; the loader's stack in
 * .bss.
 */
#ifndef GUAR_WORLD_CELLSLOTS_H
#define GUAR_WORLD_CELLSLOTS_H

#include <gctypes.h>

#include "core/arena.h"
#include "core/gamedata.h"
#include "scene/assets.h"
#include "scene/cell.h"
#include "scene/terrain.h"
#include "script/scriptstage.h"

#define CELLSLOTS_SLOTS     15 /* a 3x3 and up to six ahead */
#define CELLSLOTS_SLOT_SIZE (1024 * 1024)
#define CELLSLOTS_CELLS     (CELLSLOTS_SLOTS + 1) /* and the interior's: then come the strays' */

#define CELLSLOTS_STRAYS     16
#define CELLSLOTS_STRAY_SIZE (32 * 1024)
#define CELLSLOTS_ACTIVE     (9 + CELLSLOTS_STRAYS) /* round the player at most */

typedef enum SlotState {
    SLOT_FREE,
    SLOT_QUEUED,  /* waiting for the loader */
    SLOT_LOADING, /* the loader's: nothing else touches it */
    SLOT_LOADED,  /* done; shown by the next cellslots_update() */
    SLOT_SHOWN,
} SlotState;

typedef struct CellSlot {
    volatile SlotState state;
    volatile bool cancel; /* unloaded while loading */
    bool abandoned;       /* the loader saw the cancel and let go: too late to keep */
    bool interior;
    int x, y;            /* exteriors: the cell */
    int priority;        /* lower loads first */
    char pack_name[128]; /* the cell file: "cells/ext/-2,-9.gcl" */
    char label[128];     /* "Exterior -2, -9", "Seyda Neen, Census and Excise Office" */
    Arena arena;
    Cell cell;
    Terrain terrain;
    bool cell_ok, terrain_ok;
    StagedScript *scripts; /* the scripts its objects run, read with it (in its arena) */
    u32 script_count;
    f32 load_ms;
    GamedataStats io;  /* its own files: the cell's and the land's */
    AssetStats assets; /* the asset cache's work while it loaded */
} CellSlot;

/* Takes the MEM2 region and starts the loader. Call after gamedata_init()
 * and logfile_init_threads(). */
void cellslots_init(void);

/* A script the shown cells' loads read (scriptstore_set_source): its file
 * and size, or NULL. Main loop. */
const void *cellslots_find_script(const char *name, uint32_t hash, uint32_t *size);

/* The exterior cell at (x, y) in any state but free, or NULL. */
CellSlot *cellslots_find_exterior(int x, int y);

/* Queues an exterior cell. False when no slot is free or an interior is
 * loaded (try again later). */
bool cellslots_queue_exterior(int x, int y, int priority);

/* Queues an interior. False until every exterior slot is free. */
bool cellslots_queue_interior(const char *pack_name, const char *label);

/* Unloads a slot: free at once, or once the loader is done with it. */
void cellslots_unload(CellSlot *slot);
void cellslots_unload_all(void);

/* Takes back an unload while the slot is still loading, unless the loader
 * has already given up on it (then it's free soon, to be queued again). */
void cellslots_keep(CellSlot *slot);

/* Promotes finished loads to shown (main loop, once a frame, before
 * drawing). Returns how many were shown for the first time. */
int cellslots_update(void);

/* How many slots are queued or loading. */
int cellslots_pending(void);

/* How long a cell has taken to load lately, in ms: a running average of
 * the loads shown that rises fast and falls slowly, so slow uncached loads
 * count more than quick cached ones (500 before the first). How far ahead
 * loading has to start on this drive. */
f32 cellslots_load_ms(void);

/* All slots, for drawing the shown ones: index 0 to cellslots_count() - 1.
 * The first CELLSLOTS_CELLS are cells', the interior's the last of them. */
int cellslots_count(void);
CellSlot *cellslots_slot(int index);

/* A stray's slot, its arena empty, or NULL: all are in use. SLOT_LOADING
 * till the caller shows it. cellslots_give_back: before drawing, once its
 * models are released. */
CellSlot *cellslots_take(void);
void cellslots_give_back(CellSlot *slot);

/* Every slot's memory as one arena, for the debug overlay. */
const Arena *cellslots_summary(void);

/* The loader's thread stops after the cell it's loading. */
void cellslots_shutdown(void);

#endif

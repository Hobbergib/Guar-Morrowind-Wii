#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/mutex.h>

#include "core/log.h"
#include "core/mem2.h"
#include "core/pack.h"
#include "scene/actors.h"
#include "scene/gcl.h"
#include "scene/strays.h"
#include "script/scriptlocals.h"
#include "script/scriptstore.h"
#include "world/cellslots.h"

#define INTERIOR   CELLSLOTS_SLOTS /* the last slot: the whole region */
#define SLOT_TOTAL CELLSLOTS_CELLS

/* Below the asset loader (32), the music's reader (40) and the main loop
 * (64): loading waits for all of them, and runs while the main loop waits
 * for the GPU or the next frame. */
#define LOADER_PRIORITY 30
#define LOADER_STACK    (64 * 1024)
#define LOADER_IDLE_US  10000
#define ASSETS_WAIT_US  5000

static CellSlot s_slots[SLOT_TOTAL + CELLSLOTS_STRAYS]; /* cells, then strays */
static int s_strays;                                    /* one more than the last in use */
static u8 *s_region;
static Arena s_summary;
static mutex_t s_lock = LWP_MUTEX_NULL;
static lwp_t s_loader = LWP_THREAD_NULL;
static u8 s_loader_stack[LOADER_STACK] ATTRIBUTE_ALIGN(32);
static volatile bool s_quit;
static f32 s_load_ms = 500.0f; /* cellslots_load_ms() */

static void lock(void)
{
    LWP_MutexLock(s_lock);
}

static void unlock(void)
{
    LWP_MutexUnlock(s_lock);
}

/* The slot's references to models and textures. */
static void release_slot(CellSlot *s)
{
    if (s->cell_ok)
        cell_release(&s->cell);
    if (s->terrain_ok)
        terrain_release(&s->terrain);
}

/* On the loader's thread: whether to stop because the slot was unloaded.
 * Decided under the lock, so cellslots_keep() can't take it back later. */
static bool give_up(CellSlot *s)
{
    lock();
    if (s->cancel || s_quit)
        s->abandoned = true;
    bool stop = s->abandoned;
    unlock();
    return stop;
}

static AssetStats assets_since(AssetStats before)
{
    AssetStats now = assets_stats();
    return (AssetStats){
        .wants = now.wants - before.wants,
        .cached = now.cached - before.cached,
        .reads = now.reads - before.reads,
        .bytes = now.bytes - before.bytes,
        .microseconds = now.microseconds - before.microseconds,
        .evictions = now.evictions - before.evictions,
        .failures = now.failures - before.failures,
    };
}

/* On the loader's thread: the scripts the cell's objects run, from the
 * pack in its order, into the slot's arena (script/scriptstage.h). Last,
 * so the reads don't take turns with the asset cache's. What doesn't fit
 * is left for the main loop to read. */
static void stage_scripts(CellSlot *s)
{
    const Cell *c = &s->cell;
    if (!s->cell_ok || c->scripted_count == 0)
        return;
    StagedScript *list = arena_alloc(&s->arena, sizeof *list * c->scripted_count, 4);
    if (!list)
        return;
    char path[64];
    for (u32 i = 0; i < c->scripted_count; i++) {
        StagedScript *e = &list[i];
        const char *name = cell_string(c, c->scripted[i].script);
        memset(e, 0, sizeof *e);
        e->name = name ? name : "";
        e->hash = scriptlocals_hash(e->name);
        if (scriptstore_path(e->name, path, sizeof path)) {
            e->size = gamedata_size(path);
            e->position = gamedata_position(path);
        }
    }
    u32 count = scriptstage_plan(list, c->scripted_count);
    for (u32 i = 0; i < count && list[i].size && !give_up(s); i++) {
        if (arena_remaining(&s->arena) < list[i].size + 32)
            break;
        scriptstore_path(list[i].name, path, sizeof path);
        list[i].file = gamedata_load(path, &s->arena, NULL);
    }
    s->scripts = list;
    s->script_count = count;
}

/* On the loader's thread: the slot's files into its arena, and its models
 * and textures from the asset cache. */
static void load_slot(CellSlot *s)
{
    u64 start = gettime();
    arena_reset(&s->arena);
    memset(&s->cell, 0, sizeof s->cell);
    memset(&s->terrain, 0, sizeof s->terrain);
    s->cell_ok = s->terrain_ok = false;
    s->scripts = NULL;
    s->script_count = 0;
    gamedata_take_stats(); /* count this load's reads */
    AssetStats before = assets_stats();
    /* The cell first, so the asset cache reads its models while the land's
     * mesh is built. An exterior may have land without objects, or objects
     * without land. */
    if (s->interior || pack_find(s->pack_name))
        s->cell_ok = cell_load(&s->cell, s->pack_name, &s->arena);
    if (!s->interior && !give_up(s))
        s->terrain_ok = terrain_load(&s->terrain, s->x, s->y, &s->arena);
    /* Half-loaded data isn't drawn (or checked by memcheck). */
    if (!s->terrain_ok)
        memset(&s->terrain, 0, sizeof s->terrain);
    if (!s->cell_ok)
        memset(&s->cell, 0, sizeof s->cell);
    while (!give_up(s) && !(cell_assets_complete(&s->cell) && terrain_assets_complete(&s->terrain)))
        usleep(ASSETS_WAIT_US);
    if (s->abandoned) {
        release_slot(s);
        s->cell_ok = s->terrain_ok = false;
    } else {
        cell_count_failures(&s->cell);
        terrain_count_failures(&s->terrain);
        stage_scripts(s);
    }
    s->io = gamedata_take_stats();
    s->assets = assets_since(before);
    s->load_ms = ticks_to_microsecs(gettime() - start) / 1000.0f;
}

static void *loader_main(void *arg)
{
    (void)arg;
    while (!s_quit) {
        CellSlot *job = NULL;
        lock();
        for (int i = 0; i < SLOT_TOTAL; i++) {
            CellSlot *s = &s_slots[i];
            if (s->state == SLOT_QUEUED && (!job || s->priority < job->priority))
                job = s;
        }
        if (job)
            job->state = SLOT_LOADING;
        unlock();
        if (!job) {
            usleep(LOADER_IDLE_US);
            continue;
        }
        load_slot(job);
        lock();
        if (job->cancel || job->abandoned) {
            release_slot(job); /* unloaded as it finished (nothing, if it gave up) */
            job->cell_ok = job->terrain_ok = false;
            job->state = SLOT_FREE;
        } else {
            job->state = SLOT_LOADED;
        }
        job->cancel = job->abandoned = false;
        unlock();
    }
    return NULL;
}

void cellslots_init(void)
{
    u32 size = (u32)CELLSLOTS_SLOTS * CELLSLOTS_SLOT_SIZE;
    arena_init(&s_summary, "cells", NULL, 0);
    s_region = mem2_take(size, "cell slots");
    if (!s_region)
        return;
    if (LWP_MutexInit(&s_lock, false) != 0) {
        log_error("cell", "no mutex for the cell loader");
        s_region = NULL;
        return;
    }
    for (int i = 0; i < CELLSLOTS_SLOTS; i++)
        arena_init(&s_slots[i].arena, "cell slot", s_region + (u32)i * CELLSLOTS_SLOT_SIZE,
                   CELLSLOTS_SLOT_SIZE);
    arena_init(&s_slots[INTERIOR].arena, "interior", s_region, size);
    s_slots[INTERIOR].interior = true;
    s_summary.size = size;
    u8 *strays = mem2_take(CELLSLOTS_STRAYS * CELLSLOTS_STRAY_SIZE, "strays");
    for (int i = 0; i < CELLSLOTS_STRAYS; i++)
        arena_init(&s_slots[SLOT_TOTAL + i].arena, "stray",
                   strays ? strays + (u32)i * CELLSLOTS_STRAY_SIZE : NULL, CELLSLOTS_STRAY_SIZE);
    if (LWP_CreateThread(&s_loader, loader_main, NULL, s_loader_stack, sizeof s_loader_stack,
                         LOADER_PRIORITY) != 0) {
        log_error("cell", "couldn't start the cell loader");
        s_loader = LWP_THREAD_NULL;
        s_region = NULL;
        return;
    }
    log_info("cell", "%d slots of %u KB, loading in the background", CELLSLOTS_SLOTS,
             (unsigned)(CELLSLOTS_SLOT_SIZE / 1024));
}

const void *cellslots_find_script(const char *name, uint32_t hash, uint32_t *size)
{
    for (int i = 0; i < SLOT_TOTAL; i++) {
        const CellSlot *s = &s_slots[i];
        if (s->state != SLOT_SHOWN)
            continue; /* the loader's until then */
        const void *file = scriptstage_find(s->scripts, s->script_count, name, hash, size);
        if (file)
            return file;
    }
    return NULL;
}

CellSlot *cellslots_find_exterior(int x, int y)
{
    for (int i = 0; i < CELLSLOTS_SLOTS; i++) {
        CellSlot *s = &s_slots[i];
        if (s->state != SLOT_FREE && s->x == x && s->y == y)
            return s;
    }
    return NULL;
}

bool cellslots_queue_exterior(int x, int y, int priority)
{
    if (!s_region)
        return false;
    bool queued = false;
    lock();
    if (s_slots[INTERIOR].state == SLOT_FREE) {
        for (int i = 0; i < CELLSLOTS_SLOTS && !queued; i++) {
            CellSlot *s = &s_slots[i];
            if (s->state != SLOT_FREE)
                continue;
            s->interior = false;
            s->x = x;
            s->y = y;
            s->priority = priority;
            s->cancel = false;
            snprintf(s->pack_name, sizeof s->pack_name, "cells/ext/%d,%d.gcl", x, y);
            snprintf(s->label, sizeof s->label, "Exterior %d, %d", x, y);
            s->state = SLOT_QUEUED;
            queued = true;
        }
    }
    unlock();
    return queued;
}

bool cellslots_queue_interior(const char *pack_name, const char *label)
{
    if (!s_region)
        return false;
    bool queued = false;
    lock();
    bool all_free = s_slots[INTERIOR].state == SLOT_FREE;
    for (int i = 0; i < CELLSLOTS_SLOTS; i++)
        all_free &= s_slots[i].state == SLOT_FREE;
    if (all_free) {
        CellSlot *s = &s_slots[INTERIOR];
        s->priority = 0;
        s->cancel = false;
        snprintf(s->pack_name, sizeof s->pack_name, "%s", pack_name);
        snprintf(s->label, sizeof s->label, "%s", label);
        s->state = SLOT_QUEUED;
        queued = true;
    }
    unlock();
    return queued;
}

void cellslots_unload(CellSlot *s)
{
    if (s->state == SLOT_SHOWN) {
        strays_leave(s); /* those who have left it */
        actors_leave(s); /* where the others have walked to */
    }
    lock();
    bool was_shown = s->state == SLOT_SHOWN;
    if (s->state == SLOT_LOADING) {
        s->cancel = true;
    } else if (s->state != SLOT_FREE) {
        /* Main loop, before drawing: nothing draws it any more. */
        if (s->state == SLOT_LOADED || s->state == SLOT_SHOWN)
            release_slot(s);
        s->state = SLOT_FREE;
    }
    unlock();
    if (was_shown)
        log_info("cell", "unloaded %s", s->label);
}

void cellslots_keep(CellSlot *s)
{
    lock();
    if (s->state == SLOT_LOADING && !s->abandoned)
        s->cancel = false;
    unlock();
}

void cellslots_unload_all(void)
{
    for (int i = 0; i < SLOT_TOTAL; i++)
        cellslots_unload(&s_slots[i]);
}

static void log_load(const CellSlot *s)
{
    if (!s->cell_ok && !s->terrain_ok) {
        log_warn("cell", "%s: nothing to show (see above)", s->label);
        return;
    }
    const AssetStats *a = &s->assets;
    log_info("cell",
             "%s: %u objects, %d models (%d failed), %u terrain triangles, %u KB, loaded in %.0f "
             "ms (%u reads, %u KB, %u ms of it reading; %u of %u models and textures cached)",
             s->label, (unsigned)s->cell.ref_count, s->cell.model_count, s->cell.models_failed,
             (unsigned)s->terrain.triangles, (unsigned)(s->arena.used / 1024), s->load_ms,
             (unsigned)(s->io.reads + a->reads), (unsigned)((s->io.bytes + a->bytes) / 1024),
             (unsigned)((s->io.microseconds + a->microseconds) / 1000), (unsigned)a->cached,
             (unsigned)a->wants);
}

int cellslots_update(void)
{
    int shown = 0;
    size_t used = 0;
    for (int i = 0; i < SLOT_TOTAL; i++) {
        CellSlot *s = &s_slots[i];
        /* Only the main loop moves a slot on from loaded, so no lock. */
        if (s->state == SLOT_LOADED) {
            log_load(s);
            /* Up fast, down slowly: a slow uncached load matters more than
             * the quick cached ones around it. */
            s_load_ms += (s->load_ms - s_load_ms) * (s->load_ms > s_load_ms ? 0.5f : 0.1f);
            s->state = SLOT_SHOWN;
            shown++;
        }
        if (s->state != SLOT_FREE)
            used += s->arena.used;
    }
    /* New data may sit where an unloaded cell's was. */
    if (shown)
        model_forget_gpu_caches();
    s_summary.used = used;
    if (used > s_summary.high_water)
        s_summary.high_water = used;
    return shown;
}

int cellslots_pending(void)
{
    int pending = 0;
    for (int i = 0; i < SLOT_TOTAL; i++)
        pending += s_slots[i].state == SLOT_QUEUED || s_slots[i].state == SLOT_LOADING;
    return pending;
}

f32 cellslots_load_ms(void)
{
    return s_load_ms;
}

int cellslots_count(void)
{
    return s_region ? SLOT_TOTAL + s_strays : 0;
}

CellSlot *cellslots_slot(int index)
{
    return &s_slots[index];
}

CellSlot *cellslots_take(void)
{
    for (int i = 0; i < CELLSLOTS_STRAYS; i++) {
        CellSlot *s = &s_slots[SLOT_TOTAL + i];
        if (s->state != SLOT_FREE || !s->arena.base)
            continue;
        arena_reset(&s->arena);
        memset(&s->cell, 0, sizeof s->cell);
        s->cell_ok = s->terrain_ok = false;
        s->state = SLOT_LOADING;
        if (i >= s_strays)
            s_strays = i + 1;
        return s;
    }
    return NULL;
}

void cellslots_give_back(CellSlot *s)
{
    s->state = SLOT_FREE;
    s->cell_ok = false;
    while (s_strays && s_slots[SLOT_TOTAL + s_strays - 1].state == SLOT_FREE)
        s_strays--;
}

const Arena *cellslots_summary(void)
{
    return &s_summary;
}

void cellslots_shutdown(void)
{
    if (s_loader == LWP_THREAD_NULL)
        return;
    s_quit = true;
    LWP_JoinThread(s_loader, NULL);
    s_loader = LWP_THREAD_NULL;
}

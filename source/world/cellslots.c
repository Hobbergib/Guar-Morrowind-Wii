#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/mutex.h>

#include "core/log.h"
#include "core/mem2.h"
#include "core/pack.h"
#include "world/cellslots.h"

/* Different textures one cell can use; the busiest use a few hundred. */
#define TEXTURE_CACHE_SIZE 1024
#define INTERIOR           CELLSLOTS_SLOTS /* the last slot: the whole region */
#define SLOT_TOTAL         (CELLSLOTS_SLOTS + 1)

/* Below the music's reader (40) and the main loop (64): loading waits for
 * both, and runs while the main loop waits for the GPU or the next frame. */
#define LOADER_PRIORITY 30
#define LOADER_STACK    (64 * 1024)
#define LOADER_IDLE_US  10000

static CellSlot s_slots[SLOT_TOTAL];
static u8 *s_region;
static Arena s_summary;
static mutex_t s_lock = LWP_MUTEX_NULL;
static lwp_t s_loader = LWP_THREAD_NULL;
static u8 s_loader_stack[LOADER_STACK] ATTRIBUTE_ALIGN(32);
static volatile bool s_quit;

static void lock(void)
{
    LWP_MutexLock(s_lock);
}

static void unlock(void)
{
    LWP_MutexUnlock(s_lock);
}

/* On the loader's thread: everything the slot shows, into its arena. */
static void load_slot(CellSlot *s)
{
    u64 start = gettime();
    arena_reset(&s->arena);
    memset(&s->cell, 0, sizeof s->cell);
    memset(&s->terrain, 0, sizeof s->terrain);
    s->cell_ok = s->terrain_ok = false;
    gamedata_take_stats(); /* count this load's reads */
    if (texture_cache_init(&s->cache, &s->arena, TEXTURE_CACHE_SIZE)) {
        /* An exterior may have land without objects, or objects without land.
         * Files first, then every texture they use, each in pack order. */
        if (!s->interior)
            s->terrain_ok = terrain_load(&s->terrain, s->x, s->y, &s->arena, &s->cache);
        if (!s->cancel && (s->interior || pack_find(s->pack_name)))
            s->cell_ok = cell_load(&s->cell, s->pack_name, &s->arena, &s->cache);
        if (!s->cancel) {
            texture_cache_load(&s->cache, &s->arena);
            if (s->terrain_ok)
                terrain_take_textures(&s->terrain, &s->cache, &s->arena);
            if (s->cell_ok)
                cell_take_textures(&s->cell, &s->cache);
        }
    }
    s->io = gamedata_take_stats();
    /* Half-loaded data isn't drawn (or checked by memcheck). */
    if (!s->terrain_ok)
        memset(&s->terrain, 0, sizeof s->terrain);
    if (!s->cell_ok)
        memset(&s->cell, 0, sizeof s->cell);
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
        job->state = job->cancel ? SLOT_FREE : SLOT_LOADED;
        job->cancel = false;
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
    lock();
    bool was_shown = s->state == SLOT_SHOWN;
    if (s->state == SLOT_LOADING)
        s->cancel = true;
    else if (s->state != SLOT_FREE)
        s->state = SLOT_FREE;
    unlock();
    if (was_shown)
        log_info("cell", "unloaded %s", s->label);
}

void cellslots_keep(CellSlot *s)
{
    lock();
    if (s->state == SLOT_LOADING)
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
    log_info("cell",
             "%s: %u objects, %d models (%d failed), %u terrain triangles, %u KB, loaded in %.0f "
             "ms (%u reads, %u KB, %u ms of it reading)",
             s->label, (unsigned)s->cell.ref_count, s->cell.model_count, s->cell.models_failed,
             (unsigned)s->terrain.triangles, (unsigned)(s->arena.used / 1024), s->load_ms,
             (unsigned)s->io.reads, (unsigned)(s->io.bytes / 1024),
             (unsigned)(s->io.microseconds / 1000));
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

int cellslots_count(void)
{
    return s_region ? SLOT_TOTAL : 0;
}

CellSlot *cellslots_slot(int index)
{
    return &s_slots[index];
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

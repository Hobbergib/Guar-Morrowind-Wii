#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/mutex.h>

#include "core/blockalloc.h"
#include "core/checksum.h"
#include "core/console.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "core/mem2.h"
#include "core/pack.h"
#include "gfx/texture.h"
#include "scene/assets.h"

#define NAME_SIZE 96

/* Above the cell loader (30), below the music's reader (40) and the main
 * loop (64). */
#define LOADER_PRIORITY 32
#define LOADER_STACK    (32 * 1024)
#define LOADER_IDLE_US  5000
#define ROOM_WAIT_US    2000

/* How much of the unused files to evict for one file before sliding the
 * rest together instead: sliding costs the main loop a few milliseconds a
 * step, and evicting costs reading them again if they're wanted again. */
#define EVICT_BEFORE_SLIDING (1024 * 1024)

/* What the main loop moves in one frame when sliding files together (a
 * bigger file moves alone): on the Wii, 1 MB took 10-14 ms (moving it and
 * flushing it from the CPU's cache), too much of a 16.7 ms frame. */
#define SLIDE_STEP_BYTES (256 * 1024)

typedef enum AssetState {
    ASSET_FREE,
    ASSET_WANTED,  /* waiting for the loader */
    ASSET_LOADING, /* the loader's: its block can't move or go */
    ASSET_READY,
    ASSET_FAILED,
} AssetState;

/* In the order they're read: a model wants the others as it loads. */
typedef enum AssetKind { KIND_MODEL, KIND_ANIMSET, KIND_TEXTURE } AssetKind;

static const char *const k_kind_names[] = { "model", "animation set", "texture" };

typedef struct Asset {
    u8 state, kind;
    u8 repeats; /* textures: GX can repeat it */
    u8 no_room; /* failed for want of room: tried again when wanted again */
    u16 refs;
    u16 reserved;
    u32 released;    /* s_clock when refs last fell to 0: the oldest goes first */
    u32 ready_epoch; /* s_epoch when it loaded: drawn once the epoch moves on */
    u32 position;    /* in the pack */
    u32 file_size;
    u32 offset, size; /* its block in the region (size 0: none) */
    u32 checksum;     /* of the file as loaded (memcheck) */
    union {
        Model model;
        AnimSet set;
        GXTexObj texture;
    } u;
    char name[NAME_SIZE];
} Asset;

typedef struct SlideStats {
    u32 runs, steps, files, bytes, microseconds, longest_step;
} SlideStats;

static Asset s_assets[ASSETS_MAX];
static u64 s_keys[ASSETS_MAX]; /* each entry's name hash: scanned to find a name */
static Block s_blocks[ASSETS_MAX];
static BlockAlloc s_alloc;
static u8 *s_region;
static Arena s_summary;
static mutex_t s_lock = LWP_MUTEX_NULL;
static lwp_t s_loader = LWP_THREAD_NULL;
static u8 s_loader_stack[LOADER_STACK] ATTRIBUTE_ALIGN(32);
static volatile bool s_quit;
static int s_waiting; /* wanted, not yet taken by the loader */
static u32 s_clock;   /* counts releases, for least recently released */
static u32 s_epoch;   /* frames: moves on after the GPU's caches are dropped */
static bool s_new_data;
static u32 s_last_position; /* where the loader's last read ended */
static bool s_table_full_warned;
static AssetStats s_stats;

/* Sliding files together: the loader asks, the main loop steps. */
static volatile bool s_slide_wanted;
static volatile u32 s_slide_steps;
static int s_slide_moved; /* files the last step moved */
static SlideStats s_slide_run, s_slide_total;

static void cmd_assets(int argc, char **argv);

static void lock(void)
{
    LWP_MutexLock(s_lock);
}

static void unlock(void)
{
    LWP_MutexUnlock(s_lock);
}

static bool valid(AssetId id)
{
    return id < ASSETS_MAX && s_assets[id].state != ASSET_FREE;
}

/* Loaded, and the GPU's caches dropped since (assets_maintain()). */
static bool drawable(const Asset *a)
{
    return a->state == ASSET_READY && a->ready_epoch != s_epoch;
}

/* The functions below that end in _locked, and those that say so, need the
 * lock held. */

static AssetId find_locked(u64 key, AssetKind kind)
{
    for (int i = 0; i < ASSETS_MAX; i++)
        if (s_keys[i] == key && s_assets[i].state != ASSET_FREE && s_assets[i].kind == kind)
            return (AssetId)i;
    return ASSET_NONE;
}

static void forget_locked(AssetId id)
{
    Asset *a = &s_assets[id];
    if (a->size)
        blockalloc_remove(&s_alloc, id);
    a->size = 0;
    a->state = ASSET_FREE;
    s_keys[id] = 0;
}

static void release_locked(AssetId id)
{
    if (!valid(id) || s_assets[id].refs == 0)
        return;
    Asset *a = &s_assets[id];
    if (--a->refs)
        return;
    if (a->state == ASSET_WANTED) { /* never read: nothing to keep */
        s_waiting--;
        forget_locked(id);
    } else if (a->state == ASSET_FAILED && a->no_room) {
        forget_locked(id);
    } else {
        a->released = ++s_clock;
    }
}

/* An unused file goes; a model lets go of its textures and its set. */
static void evict_locked(AssetId id)
{
    Asset *a = &s_assets[id];
    if (a->kind == KIND_MODEL && a->state == ASSET_READY) {
        const Model *m = &a->u.model;
        for (int i = 0; i < model_texture_count(m); i++)
            release_locked(m->texture_ids[i]);
        release_locked(m->set_id);
    }
    forget_locked(id);
    s_stats.evictions++;
}

/* The unused entry released longest ago (with_block: one holding memory). */
static AssetId oldest_unused_locked(bool with_block)
{
    AssetId best = ASSET_NONE;
    for (int i = 0; i < ASSETS_MAX; i++) {
        const Asset *a = &s_assets[i];
        if (a->refs || (a->state != ASSET_READY && a->state != ASSET_FAILED) ||
            (with_block && !a->size))
            continue;
        if (best == ASSET_NONE || (s32)(a->released - s_assets[best].released) < 0)
            best = (AssetId)i;
    }
    return best;
}

static AssetId new_entry_locked(void)
{
    for (int i = 0; i < ASSETS_MAX; i++)
        if (s_assets[i].state == ASSET_FREE)
            return (AssetId)i;
    AssetId old = oldest_unused_locked(false);
    if (old != ASSET_NONE)
        evict_locked(old);
    return old;
}

static AssetId want(const char *name, AssetKind kind, const char *user)
{
    if (!s_region || !name)
        return ASSET_NONE;
    if (!name[0]) { /* the converter found no file for it */
        log_warn("assets", "%s: a %s with no name (drawn without it)", user, k_kind_names[kind]);
        return ASSET_NONE;
    }
    if (strlen(name) >= NAME_SIZE) {
        log_warn("assets", "%s: %s: the name is too long", user, name);
        return ASSET_NONE;
    }
    /* Looked up before taking the lock: the pack's index doesn't change. */
    u32 size = gamedata_size(name);
    u32 position = gamedata_position(name);
    u64 key = pack_hash(name);
    bool created = false, full = false;

    lock();
    s_stats.wants++;
    AssetId id = find_locked(key, kind);
    if (id != ASSET_NONE) {
        s_stats.cached += s_assets[id].state != ASSET_FAILED;
    } else if ((id = new_entry_locked()) != ASSET_NONE) {
        Asset *a = &s_assets[id];
        memset(a, 0, sizeof *a);
        a->kind = (u8)kind;
        a->state = size ? ASSET_WANTED : ASSET_FAILED;
        a->position = position;
        a->file_size = size;
        snprintf(a->name, sizeof a->name, "%s", name);
        s_keys[id] = key;
        s_waiting += size != 0;
        s_stats.failures += size == 0;
        s_table_full_warned = false;
        created = true;
    } else {
        full = !s_table_full_warned;
        s_table_full_warned = true;
    }
    if (id != ASSET_NONE) {
        Asset *a = &s_assets[id];
        if (a->state == ASSET_FAILED && a->no_room) { /* there may be room now */
            a->state = ASSET_WANTED;
            a->no_room = false;
            s_waiting++;
        }
        a->refs++;
    }
    unlock();

    if (created && !size)
        log_warn("assets", "%s: %s is missing", user, name);
    if (full)
        log_warn("assets", "%s: %s: the table is full (%d files in use)", user, name, ASSETS_MAX);
    return id;
}

AssetId assets_want_model(const char *name, const char *user)
{
    return want(name, KIND_MODEL, user);
}

AssetId assets_want_texture(const char *name, const char *user)
{
    return want(name, KIND_TEXTURE, user);
}

void assets_release(AssetId id)
{
    if (!s_region || id == ASSET_NONE)
        return;
    lock();
    release_locked(id);
    unlock();
}

void assets_release_all(AssetId *ids, int count)
{
    if (!s_region || !ids)
        return;
    lock();
    for (int i = 0; i < count; i++) {
        release_locked(ids[i]);
        ids[i] = ASSET_NONE;
    }
    unlock();
}

/* Nothing more to wait for: ready to draw, failed, or none. */
static bool settled(AssetId id)
{
    return !valid(id) || s_assets[id].state == ASSET_FAILED || drawable(&s_assets[id]);
}

static bool complete_locked(AssetId id)
{
    if (!valid(id))
        return true;
    const Asset *a = &s_assets[id];
    if (a->state == ASSET_FAILED)
        return true;
    if (!drawable(a))
        return false;
    if (a->kind == KIND_MODEL) {
        const Model *m = &a->u.model;
        for (int i = 0; i < model_texture_count(m); i++)
            if (!settled(m->texture_ids[i]))
                return false;
        return settled(m->set_id);
    }
    return true;
}

bool assets_complete(AssetId id)
{
    return assets_all_complete(&id, 1);
}

bool assets_all_complete(const AssetId *ids, int count)
{
    if (!s_region)
        return true;
    bool complete = true;
    lock();
    for (int i = 0; i < count && complete; i++)
        complete = complete_locked(ids[i]);
    unlock();
    return complete;
}

const Model *assets_model(AssetId id)
{
    if (!valid(id) || s_assets[id].kind != KIND_MODEL || !drawable(&s_assets[id]))
        return NULL;
    return &s_assets[id].u.model;
}

bool assets_texture(AssetId id, GXTexObj *obj, bool *repeats)
{
    if (!valid(id) || s_assets[id].kind != KIND_TEXTURE || !drawable(&s_assets[id]))
        return false;
    *obj = s_assets[id].u.texture;
    *repeats = s_assets[id].repeats;
    return true;
}

const AnimSet *assets_animset(AssetId id)
{
    if (!valid(id) || s_assets[id].kind != KIND_ANIMSET || !drawable(&s_assets[id]))
        return NULL;
    return &s_assets[id].u.set;
}

bool assets_failed(AssetId id)
{
    return !valid(id) || s_assets[id].state == ASSET_FAILED;
}

int assets_missing_textures(AssetId id)
{
    if (!valid(id))
        return 0;
    int missing = 0;
    lock();
    const Asset *a = &s_assets[id];
    if (a->kind == KIND_MODEL && a->state == ASSET_READY) {
        const Model *m = &a->u.model;
        for (int i = 0; i < model_texture_count(m); i++)
            missing += assets_failed(m->texture_ids[i]);
    }
    unlock();
    return missing;
}

u32 assets_bytes(AssetId id)
{
    if (!valid(id))
        return 0;
    lock();
    const Asset *a = &s_assets[id];
    u32 bytes = a->size;
    if (a->kind == KIND_MODEL && a->state == ASSET_READY) {
        const Model *m = &a->u.model;
        for (int i = 0; i < model_texture_count(m); i++)
            if (valid(m->texture_ids[i]))
                bytes += s_assets[m->texture_ids[i]].size;
        if (valid(m->set_id))
            bytes += s_assets[m->set_id].size;
    }
    unlock();
    return bytes;
}

u64 assets_key(AssetId id)
{
    return valid(id) ? s_keys[id] : 0;
}

AssetStats assets_stats(void)
{
    if (!s_region)
        return (AssetStats){ 0 };
    lock();
    AssetStats stats = s_stats;
    unlock();
    return stats;
}

int assets_waiting(void)
{
    if (!s_region)
        return 0;
    int waiting = 0;
    lock();
    for (int i = 0; i < ASSETS_MAX; i++)
        waiting += s_assets[i].state == ASSET_WANTED || s_assets[i].state == ASSET_LOADING;
    unlock();
    return waiting;
}

/* Room for a block of size bytes for asset id, or false if the files in
 * use leave too little. Loader thread, lock held; it lets go of the lock
 * while it waits for the main loop to slide files together. */
static bool make_room_locked(AssetId id, u32 size)
{
    u32 evicted = 0;
    for (;;) {
        u32 offset;
        if (blockalloc_find(&s_alloc, size, &offset) &&
            blockalloc_add(&s_alloc, offset, size, id)) {
            s_assets[id].offset = offset;
            s_assets[id].size = size;
            s_slide_wanted = false;
            return true;
        }
        bool enough = blockalloc_free(&s_alloc) >= size;
        if (!enough || evicted < EVICT_BEFORE_SLIDING) {
            AssetId old = oldest_unused_locked(true);
            if (old != ASSET_NONE) {
                evicted += s_assets[old].size;
                evict_locked(old);
                continue;
            }
        }
        if (!enough || s_quit) {
            s_slide_wanted = false;
            return false;
        }
        /* Enough room, in pieces: the main loop slides the files together
         * a step at a time, at the start of each frame. */
        u32 steps = s_slide_steps;
        s_slide_wanted = true;
        while (s_slide_steps == steps && !s_quit) {
            unlock();
            usleep(ROOM_WAIT_US);
            lock();
        }
        if (s_slide_moved == 0 && !s_quit) {
            /* Nothing left to slide, and still no gap: free more. */
            AssetId old = oldest_unused_locked(true);
            if (old == ASSET_NONE) {
                s_slide_wanted = false;
                return false;
            }
            evicted += s_assets[old].size;
            evict_locked(old);
        }
    }
}

/* The next file to read: models first (they want their animation sets and
 * textures as they load), then those; each kind in pack order, starting from where the
 * last read ended, so the pack's file is read forward. */
static AssetId next_wanted_locked(void)
{
    AssetId best = ASSET_NONE;
    u64 best_rank = 0;
    for (int i = 0; i < ASSETS_MAX; i++) {
        const Asset *a = &s_assets[i];
        if (a->state != ASSET_WANTED)
            continue;
        u64 rank = (u64)a->kind << 33 | (u64)(a->position < s_last_position) << 32 | a->position;
        if (best == ASSET_NONE || rank < best_rank) {
            best = (AssetId)i;
            best_rank = rank;
        }
    }
    return best;
}

/* What a model needs besides its own file. */
static AssetId want_for(const char *name, bool animation_set, void *model_name)
{
    return want(name, animation_set ? KIND_ANIMSET : KIND_TEXTURE, (const char *)model_name);
}

/* Reads the next wanted file. False when nothing is wanted. */
static bool load_next(void)
{
    lock();
    AssetId id = s_waiting > 0 ? next_wanted_locked() : ASSET_NONE;
    if (id == ASSET_NONE) {
        unlock();
        return false;
    }
    Asset *a = &s_assets[id]; /* loading: it stays where it is */
    a->state = ASSET_LOADING;
    s_waiting--;
    char name[NAME_SIZE];
    snprintf(name, sizeof name, "%s", a->name);
    AssetKind kind = (AssetKind)a->kind;
    u32 file_size = a->file_size, block = (file_size + 31) & ~31u;
    bool room = make_room_locked(id, block);
    u8 *data = room ? s_region + a->offset : NULL;
    unlock();

    bool ok = false, repeats = false;
    Model model;
    AnimSet set;
    GXTexObj texture;
    u32 checksum = 0;
    if (room) {
        Arena arena; /* the block, for gamedata_load() */
        arena_init(&arena, "asset cache", data, block);
        size_t got = 0;
        ok = gamedata_load(name, &arena, &got) == data && got == file_size;
        if (ok && kind == KIND_MODEL) {
            ok = model_parse(&model, data, file_size, name, want_for, name);
            DCFlushRange(data, file_size); /* the texture ids written over the names */
        } else if (ok && kind == KIND_ANIMSET) {
            ok = animset_parse(&set, data, file_size);
            if (!ok)
                log_warn("assets", "%s isn't a valid .gan file (build the pack again)", name);
        } else if (ok) {
            ok = texture_init_gtx(&texture, data, file_size, &repeats);
            if (!ok)
                log_warn("assets", "%s isn't a valid .gtx file", name);
        }
        if (ok)
            checksum = checksum_add(CHECKSUM_START, data, file_size);
    } else if (!s_quit) {
        log_warn("assets", "%s: no room (%u KB): the cache is full of files in use", name,
                 (unsigned)(file_size / 1024));
    }
    GamedataStats io = gamedata_take_stats();

    lock();
    if (ok) {
        if (kind == KIND_MODEL)
            a->u.model = model;
        else if (kind == KIND_ANIMSET)
            a->u.set = set;
        else
            a->u.texture = texture;
        a->repeats = repeats;
        a->checksum = checksum;
        a->ready_epoch = s_epoch;
        a->state = ASSET_READY;
        s_new_data = true;
    } else {
        if (a->size)
            blockalloc_remove(&s_alloc, id);
        a->size = 0;
        a->state = ASSET_FAILED;
        a->no_room = !room;
        s_stats.failures++;
        if (a->refs == 0 && a->no_room)
            forget_locked(id);
    }
    s_last_position = a->position + file_size;
    s_stats.reads += io.reads;
    s_stats.bytes += io.bytes;
    s_stats.microseconds += io.microseconds;
    unlock();
    return true;
}

static void *loader_main(void *arg)
{
    (void)arg;
    while (!s_quit)
        if (!load_next())
            usleep(LOADER_IDLE_US);
    return NULL;
}

void assets_init(void)
{
    arena_init(&s_summary, "assets", NULL, 0);
    console_add_command("assets", "assets            what the model and texture cache holds",
                        cmd_assets);
    if (LWP_MutexInit(&s_lock, false) != 0) {
        log_error("assets", "no mutex for the asset cache");
        return;
    }
    u8 *region = mem2_take(ASSETS_REGION_SIZE, "asset cache");
    if (!region)
        return;
    blockalloc_init(&s_alloc, ASSETS_REGION_SIZE, s_blocks, ASSETS_MAX);
    if (LWP_CreateThread(&s_loader, loader_main, NULL, s_loader_stack, sizeof s_loader_stack,
                         LOADER_PRIORITY) != 0) {
        log_error("assets", "couldn't start the asset loader");
        s_loader = LWP_THREAD_NULL;
        return;
    }
    s_region = region;
    s_summary.size = ASSETS_REGION_SIZE;
    log_info("assets", "%u KB for models and textures, %d files at most",
             (unsigned)(ASSETS_REGION_SIZE / 1024), ASSETS_MAX);
}

static bool can_slide(uint16_t owner, void *ctx)
{
    (void)ctx;
    return s_assets[owner].state == ASSET_READY;
}

static void slide(uint16_t owner, uint32_t from, uint32_t to, uint32_t size, void *ctx)
{
    (void)ctx;
    Asset *a = &s_assets[owner];
    memmove(s_region + to, s_region + from, size);
    DCFlushRange(s_region + to, size);
    a->offset = to;
    if (a->kind == KIND_MODEL)
        model_rebase(&a->u.model, s_region + to);
    else if (a->kind == KIND_ANIMSET)
        animset_rebase(&a->u.set, s_region + to);
    else
        texture_init_gtx(&a->u.texture, s_region + to, a->file_size, NULL);
    s_slide_run.files++;
    s_slide_run.bytes += size;
}

void assets_maintain(void)
{
    if (!s_region)
        return;
    SlideStats finished = { 0 };
    lock();
    if (s_slide_wanted) {
        u64 start = gettime();
        s_slide_moved = blockalloc_compact(&s_alloc, SLIDE_STEP_BYTES, can_slide, slide, NULL);
        u32 us = (u32)ticks_to_microsecs(gettime() - start);
        s_slide_steps++;
        s_slide_run.steps++;
        s_slide_run.microseconds += us;
        if (us > s_slide_run.longest_step)
            s_slide_run.longest_step = us;
        s_new_data |= s_slide_moved > 0;
    } else if (s_slide_run.steps) {
        /* The loader found its room: the run is over. */
        finished = s_slide_run;
        s_slide_total.runs++;
        s_slide_total.steps += finished.steps;
        s_slide_total.files += finished.files;
        s_slide_total.bytes += finished.bytes;
        s_slide_total.microseconds += finished.microseconds;
        if (finished.longest_step > s_slide_total.longest_step)
            s_slide_total.longest_step = finished.longest_step;
        memset(&s_slide_run, 0, sizeof s_slide_run);
    }
    /* New data may sit where old data was, in the GPU's caches. Anything
     * loaded before this point can be drawn from the next epoch on. */
    if (s_new_data) {
        model_forget_gpu_caches();
        s_new_data = false;
    }
    s_epoch++;
    s_summary.used = s_alloc.used;
    if (s_summary.used > s_summary.high_water)
        s_summary.high_water = s_summary.used;
    unlock();
    if (finished.steps)
        log_info("assets", "slid %u files (%u KB) together in %u steps: %u ms, the longest %u ms",
                 (unsigned)finished.files, (unsigned)(finished.bytes / 1024),
                 (unsigned)finished.steps, (unsigned)(finished.microseconds / 1000),
                 (unsigned)(finished.longest_step / 1000));
}

int assets_memcheck(void)
{
    if (!s_region) {
        console_print("assets: no cache");
        return 0;
    }
    enum { NAMED = 8 };
    char changed_names[NAMED][NAME_SIZE];
    int checked = 0, changed = 0;
    lock();
    for (int i = 0; i < ASSETS_MAX; i++) {
        const Asset *a = &s_assets[i];
        if (a->state != ASSET_READY)
            continue;
        checked++;
        if (checksum_add(CHECKSUM_START, s_region + a->offset, a->file_size) == a->checksum)
            continue;
        if (changed < NAMED)
            snprintf(changed_names[changed], NAME_SIZE, "%s", a->name);
        changed++;
    }
    unlock();
    for (int i = 0; i < changed && i < NAMED; i++)
        log_warn("memcheck", "%s changed in memory", changed_names[i]);
    if (changed) {
        console_printf("assets: %d of %d files CHANGED in memory (the log names them)", changed,
                       checked);
        log_warn("memcheck", "assets: %d of %d files changed", changed, checked);
    } else {
        console_printf("assets: %d models and textures unchanged since they loaded", checked);
        log_info("memcheck", "assets: %d files unchanged", checked);
    }
    return changed;
}

const Arena *assets_summary(void)
{
    return &s_summary;
}

void assets_shutdown(void)
{
    if (s_loader == LWP_THREAD_NULL)
        return;
    s_quit = true;
    LWP_JoinThread(s_loader, NULL);
    s_loader = LWP_THREAD_NULL;
}

static void cmd_assets(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    assets_report();
}

void assets_report(void)
{
    if (!s_region) {
        console_print("no asset cache (the log says why)");
        return;
    }
    int used = 0, unused = 0, failed = 0, waiting = 0;
    u32 in_use = 0;
    lock();
    for (int i = 0; i < ASSETS_MAX; i++) {
        const Asset *a = &s_assets[i];
        if (a->state == ASSET_READY && a->refs > 0)
            in_use += a->size;
        used += a->state == ASSET_READY && a->refs > 0;
        unused += a->state == ASSET_READY && a->refs == 0;
        failed += a->state == ASSET_FAILED;
        waiting += a->state == ASSET_WANTED || a->state == ASSET_LOADING;
    }
    u32 bytes = s_alloc.used, gap = blockalloc_largest_gap(&s_alloc);
    AssetStats st = s_stats;
    SlideStats slid = s_slide_total;
    unlock();
    /* In the log too, so a log from the Wii has them. */
    char line[3][192];
    snprintf(line[0], sizeof line[0],
             "%u of %u KB used (largest gap %u KB): %d files in use (%u KB), %d kept unused, %d "
             "failed, %d waiting",
             (unsigned)(bytes / 1024), (unsigned)(ASSETS_REGION_SIZE / 1024),
             (unsigned)(gap / 1024), used, (unsigned)(in_use / 1024), unused, failed, waiting);
    snprintf(line[1], sizeof line[1],
             "since start: %u wanted (%u found cached), %u read (%u KB, %u ms), %u evicted",
             (unsigned)st.wants, (unsigned)st.cached, (unsigned)st.reads,
             (unsigned)(st.bytes / 1024), (unsigned)(st.microseconds / 1000),
             (unsigned)st.evictions);
    snprintf(line[2], sizeof line[2],
             "slid together %u times: %u files, %u KB, %u steps, the longest %u ms",
             (unsigned)slid.runs, (unsigned)slid.files, (unsigned)(slid.bytes / 1024),
             (unsigned)slid.steps, (unsigned)(slid.longest_step / 1000));
    for (int i = 0; i < 3; i++) {
        console_print(line[i]);
        log_info("assets", "%s", line[i]);
    }
}

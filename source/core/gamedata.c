#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/mutex.h>

#include "core/console.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "core/mem2.h"
#include "core/pack.h"
#include "core/storage.h"

#define PACK_NAME     "data/guar.pak"
#define STATS_THREADS 4

/* The pack has one file handle, so a seek and its read must not be split
 * by another thread's (the cell loader and the main loop both read). */
static mutex_t s_pack_lock = LWP_MUTEX_NULL;

/* Read counts per thread, so a load's numbers are its own. */
typedef struct ThreadStats {
    lwp_t thread;
    bool used;
    GamedataStats stats;
} ThreadStats;

static ThreadStats s_stats[STATS_THREADS];

static void cmd_pack(int argc, char **argv);

void gamedata_init(void)
{
    if (LWP_MutexInit(&s_pack_lock, false) != 0)
        s_pack_lock = LWP_MUTEX_NULL;
    console_add_command("pack", "pack              show what built the pack", cmd_pack);
    char path[256];
    if (!storage_path(path, sizeof path, PACK_NAME))
        return;
    if (pack_open(path)) {
        log_info("data", "pack %s: %u files", PACK_NAME, (unsigned)pack_count());
    } else if (strcmp(pack_error(), "not found") == 0) {
        log_info("data", "no pack: using loose files in data/");
    } else {
        log_warn("data", "pack %s: %s; using loose files in data/", PACK_NAME, pack_error());
    }
}

void gamedata_shutdown(void)
{
    pack_close();
}

bool gamedata_from_pack(void)
{
    return pack_is_open();
}

static void lock_pack(void)
{
    if (s_pack_lock != LWP_MUTEX_NULL)
        LWP_MutexLock(s_pack_lock);
}

static void unlock_pack(void)
{
    if (s_pack_lock != LWP_MUTEX_NULL)
        LWP_MutexUnlock(s_pack_lock);
}

static bool read_entry(const PackEntry *entry, void *dst)
{
    lock_pack();
    bool ok = pack_read(entry, dst);
    unlock_pack();
    return ok;
}

/* The calling thread's counts (the last entry if more threads read). */
static GamedataStats *thread_stats(void)
{
    lwp_t self = LWP_GetSelf();
    lock_pack();
    ThreadStats *found = &s_stats[STATS_THREADS - 1];
    for (int i = 0; i < STATS_THREADS; i++) {
        if (s_stats[i].used && s_stats[i].thread == self) {
            found = &s_stats[i];
            break;
        }
        if (!s_stats[i].used) {
            s_stats[i].used = true;
            s_stats[i].thread = self;
            found = &s_stats[i];
            break;
        }
    }
    unlock_pack();
    return &found->stats;
}

u32 gamedata_size(const char *name)
{
    if (pack_is_open()) {
        const PackEntry *entry = pack_find(name);
        return entry ? entry->size : 0;
    }
    char relative[256], path[256];
    struct stat st;
    snprintf(relative, sizeof relative, "data/%s", name);
    if (!storage_path(path, sizeof path, relative) || stat(path, &st) != 0 || st.st_size <= 0)
        return 0;
    return (u32)st.st_size;
}

u32 gamedata_position(const char *name)
{
    const PackEntry *entry = pack_is_open() ? pack_find(name) : NULL;
    return entry ? entry->offset : 0;
}

GamedataStats gamedata_take_stats(void)
{
    GamedataStats *mine = thread_stats();
    GamedataStats stats = *mine;
    memset(mine, 0, sizeof *mine);
    return stats;
}

static bool read_part(const char *name, u32 offset, void *dst, u32 size)
{
    if (pack_is_open()) {
        const PackEntry *entry = pack_find(name);
        lock_pack();
        bool ok = entry && pack_read_part(entry, offset, dst, size);
        unlock_pack();
        return ok;
    }
    char relative[256], path[256];
    snprintf(relative, sizeof relative, "data/%s", name);
    FILE *f = storage_path(path, sizeof path, relative) ? fopen(path, "rb") : NULL;
    if (!f)
        return false;
    bool ok = fseek(f, (long)offset, SEEK_SET) == 0 && fread(dst, 1, size, f) == size;
    fclose(f);
    return ok;
}

bool gamedata_read(const char *name, u32 offset, void *dst, u32 size)
{
    u64 start = gettime();
    bool ok = read_part(name, offset, dst, size);
    GamedataStats *stats = thread_stats();
    stats->microseconds += (u32)ticks_to_microsecs(gettime() - start);
    stats->reads++;
    stats->bytes += ok ? size : 0;
    if (!ok)
        log_warn("data", "%s: couldn't read %u bytes at %u", name, (unsigned)size,
                 (unsigned)offset);
    return ok;
}

void *gamedata_load_kept(const char *name, const char *what, size_t *size_out)
{
    const u32 size = gamedata_size(name);
    void *memory = size ? mem2_take(size, what) : NULL;
    if (!memory || !gamedata_read(name, 0, memory, size))
        return NULL;
    if (size_out)
        *size_out = size;
    return memory;
}

static void *load(const char *name, Arena *arena, size_t *size_out);

void *gamedata_load(const char *name, Arena *arena, size_t *size_out)
{
    size_t size = 0;
    u64 start = gettime();
    void *data = load(name, arena, &size);
    GamedataStats *stats = thread_stats();
    stats->microseconds += (u32)ticks_to_microsecs(gettime() - start);
    stats->reads++;
    stats->bytes += (u32)size;
    if (size_out)
        *size_out = size;
    return data;
}

static void *load(const char *name, Arena *arena, size_t *size_out)
{
    if (!pack_is_open()) {
        char path[256];
        snprintf(path, sizeof path, "data/%s", name);
        return storage_load(path, arena, size_out);
    }
    const PackEntry *entry = pack_find(name);
    if (!entry)
        return NULL;
    size_t mark = arena_mark(arena);
    void *data = arena_alloc(arena, entry->size ? entry->size : 1, 32);
    if (!data) {
        log_warn("data", "%s: %u bytes don't fit in the %s arena", name, (unsigned)entry->size,
                 arena->name);
        return NULL;
    }
    if (!read_entry(entry, data)) {
        arena_rewind(arena, mark);
        log_warn("data", "%s: read failed", name);
        return NULL;
    }
    DCFlushRange(data, entry->size);
    if (size_out)
        *size_out = entry->size;
    return data;
}

char *gamedata_load_text(const char *name, size_t *size_out)
{
    char *text = NULL;
    size_t size = 0;
    if (pack_is_open()) {
        const PackEntry *entry = pack_find(name);
        if (!entry || !(text = malloc(entry->size + 1)))
            return NULL;
        if (!read_entry(entry, text)) {
            free(text);
            return NULL;
        }
        size = entry->size;
    } else {
        char relative[256], path[256];
        struct stat st;
        snprintf(relative, sizeof relative, "data/%s", name);
        if (!storage_path(path, sizeof path, relative) || stat(path, &st) != 0)
            return NULL;
        FILE *f = fopen(path, "rb");
        size = (size_t)st.st_size;
        if (!f || !(text = malloc(size + 1)) || fread(text, 1, size, f) != size) {
            if (f)
                fclose(f);
            free(text);
            return NULL;
        }
        fclose(f);
    }
    text[size] = '\0';
    if (size_out)
        *size_out = size;
    return text;
}

static void cmd_pack(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (!pack_is_open()) {
        console_print("no pack: models come from loose files in data/");
        return;
    }
    char *info = gamedata_load_text("pack/info.txt", NULL);
    console_printf("%s: %u files", PACK_NAME, (unsigned)pack_count());
    for (char *line = info ? strtok(info, "\n") : NULL; line; line = strtok(NULL, "\n"))
        console_print(line);
    free(info);
}

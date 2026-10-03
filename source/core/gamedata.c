#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <gccore.h>
#include <ogc/lwp_watchdog.h>

#include "core/console.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "core/pack.h"
#include "core/storage.h"

#define PACK_NAME "data/guar.pak"

static void cmd_pack(int argc, char **argv);

void gamedata_init(void)
{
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

static GamedataStats s_stats;

u32 gamedata_position(const char *name)
{
    const PackEntry *entry = pack_is_open() ? pack_find(name) : NULL;
    return entry ? entry->offset : 0;
}

GamedataStats gamedata_take_stats(void)
{
    GamedataStats stats = s_stats;
    memset(&s_stats, 0, sizeof s_stats);
    return stats;
}

static void *load(const char *name, Arena *arena, size_t *size_out);

void *gamedata_load(const char *name, Arena *arena, size_t *size_out)
{
    size_t size = 0;
    u64 start = gettime();
    void *data = load(name, arena, &size);
    s_stats.microseconds += (u32)ticks_to_microsecs(gettime() - start);
    s_stats.reads++;
    s_stats.bytes += (u32)size;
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
    if (!pack_read(entry, data)) {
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
        if (!pack_read(entry, text)) {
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

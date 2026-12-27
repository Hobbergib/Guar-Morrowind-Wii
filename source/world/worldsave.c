#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/console.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "core/mem2.h"
#include "core/storage.h"
#include "game/inventory.h"
#include "game/journal.h"
#include "scene/actors.h"
#include "scene/strays.h"
#include "world/away.h"
#include "world/farparts.h"
#include "world/itemstore.h"
#include "world/orders.h"
#include "world/relations.h"
#include "world/worldsave.h"

#define SAVE_FOLDER    "saves"
#define SAVE_NAME      "saves/world.gws"
#define FAR_PARTS_NAME "pack/farparts.bin"

static bool s_ready;
static bool s_warned_nearly_full;

static void cmd_ws(int argc, char **argv);

void worldsave_init(void)
{
    size_t size = worldstate_memory_size(WORLDSTATE_CAPACITY);
    void *mem = mem2_take((u32)size, "world state");
    s_ready = mem && worldstate_init(mem, size, WORLDSTATE_CAPACITY);
    if (s_ready)
        log_info("world", "room for %u changed objects", (unsigned)WORLDSTATE_CAPACITY);
    size = orders_memory_size(ORDERS_CAPACITY);
    if (!orders_init(mem2_take((u32)size, "actors' orders"), size, ORDERS_CAPACITY))
        log_warn("world", "no room to remember what scripts tell actors");
    size = away_memory_size(AWAY_CAPACITY);
    if (!away_init(mem2_take((u32)size, "actors away"), size, AWAY_CAPACITY))
        log_warn("world", "no room to remember who has left their cell");
    const void *parts = gamedata_load_kept(FAR_PARTS_NAME, "far people", &size);
    if (parts && farparts_use(parts, size))
        log_info("world", "%u people can be sent from afar", farparts_count());
    else
        log_info("world", "nobody can be sent from afar: the pack has none this version reads");
    size = relations_memory_size(RELATIONS_CAPACITY);
    if (!relations_init(mem2_take((u32)size, "people's feelings"), size, RELATIONS_CAPACITY))
        log_warn("world", "no room to remember what people think of the player");
    console_add_command("ws", "ws [clear|save|load]  the world state: changed objects (debug)",
                        cmd_ws);
}

bool worldsave_check(WorldResult result, const char *what)
{
    if (result == WS_FULL) {
        console_printf("Can't %s: the world state is full (%u objects changed)", what,
                       (unsigned)worldstate_count());
        log_warn("world", "full: couldn't %s (%u of %u objects changed)", what,
                 (unsigned)worldstate_count(), (unsigned)worldstate_capacity());
        return false;
    }
    if (worldstate_nearly_full() && !s_warned_nearly_full) {
        s_warned_nearly_full = true;
        log_warn("world", "the world state is 90%% full (%u of %u objects changed)",
                 (unsigned)worldstate_count(), (unsigned)worldstate_capacity());
    }
    return true;
}

static void report(const char *done)
{
    u32 count = worldstate_count();
    console_printf("%s%u of %u objects changed (%u KB to save), longest lookup %u", done,
                   (unsigned)count, (unsigned)worldstate_capacity(),
                   (unsigned)((worldstate_write(NULL, 0) + 1023) / 1024),
                   (unsigned)worldstate_longest_probe());
    console_printf("what %u actors are at is remembered, and %u away from their cells",
                   (unsigned)orders_count(), (unsigned)away_count());
    console_printf("%u people have talked to you, or feel otherwise than they did; the journal "
                   "has %d entries",
                   (unsigned)relations_count(), journal_written());
    console_printf("the things of %u are kept, in %u stacks", (unsigned)itemstore_stores(),
                   (unsigned)itemstore_stacks());
    log_info("world", "%s%u objects changed", done, (unsigned)count);
}

/* What comes after the world state in a file, one after another. */
static const struct {
    size_t (*write)(void *buf, size_t size);
    size_t (*read)(const void *buf, size_t size); /* how much of it was this; 0: it's not */
    void (*clear)(void);
} k_parts[] = {
    { orders_write, orders_read, orders_clear },
    { away_write, away_read, away_clear },
    { relations_write, relations_read, relations_clear },
    { journal_write, journal_read, journal_clear },
    { itemstore_write, itemstore_read, inventory_clear },
};
#define PARTS (sizeof k_parts / sizeof k_parts[0])

static void save(void)
{
    actors_store_all(); /* where they've walked to, and what they're at */
    size_t size = worldstate_write(NULL, 0);
    for (size_t i = 0; i < PARTS; i++)
        size += k_parts[i].write(NULL, 0);
    char *buf = malloc(size);
    if (!buf) {
        console_print("ws save: no memory for the buffer");
        return;
    }
    size_t at = worldstate_write(buf, size);
    for (size_t i = 0; i < PARTS; i++)
        at += k_parts[i].write(buf + at, size - at);
    storage_make_folder(SAVE_FOLDER);
    if (storage_write_safely(SAVE_NAME, buf, size))
        report("saved to " SAVE_NAME ": ");
    else
        console_print("ws save: couldn't write " SAVE_NAME " (the log says why)");
    free(buf);
}

/* What comes after the world state, as it was written: a file from before
 * there was more has less. */
static void load_rest(const char *file, size_t size)
{
    size_t at = worldstate_write(NULL, 0);
    for (size_t i = 0; i < PARTS; i++) {
        const size_t read = at < size ? k_parts[i].read(file + at, size - at) : 0;
        at += read;
        if (!read)
            k_parts[i].clear();
    }
    actors_resume();
}

static void load(void)
{
    char path[256];
    FILE *f = storage_path(path, sizeof path, SAVE_NAME) ? fopen(path, "rb") : NULL;
    if (!f) {
        console_print("ws load: no " SAVE_NAME " (ws save makes one)");
        return;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    void *buf = size > 0 ? malloc((size_t)size) : NULL;
    bool ok =
        buf && fread(buf, 1, (size_t)size, f) == (size_t)size && worldstate_read(buf, (size_t)size);
    if (ok) {
        strays_put_away(false);
        load_rest(buf, (size_t)size);
    }
    fclose(f);
    free(buf);
    if (ok)
        report("loaded " SAVE_NAME ": ");
    else
        console_print("ws load: " SAVE_NAME " is damaged, too big or from an older "
                      "version; nothing changed");
}

static void cmd_ws(int argc, char **argv)
{
    if (!s_ready) {
        console_print("no world state (the log says why)");
        return;
    }
    const char *what = argc > 1 ? argv[1] : "";
    if (!strcmp(what, "clear")) {
        strays_put_away(false);
        worldstate_clear();
        for (size_t i = 0; i < PARTS; i++)
            k_parts[i].clear();
        actors_resume();
        s_warned_nearly_full = false;
        report("cleared: ");
    } else if (!strcmp(what, "save")) {
        save();
    } else if (!strcmp(what, "load")) {
        load();
    } else {
        report("");
    }
}

#include <stdlib.h>

#include <ogc/lwp_watchdog.h>

#include "core/console.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "core/mem2.h"
#include "core/pack.h"
#include "game/inventory.h"
#include "script/scriptrun.h"
#include "world/itemstore.h"

#define ITEMS_NAME "pack/items.bin"

static ItemFile s_file;

static bool owner_of(const ScriptTarget *t, ItemOwner *out)
{
    return itemstore_owner(pack_hash(t->object), t->is_player, t->ref, out);
}

int inventory_count(const char *id)
{
    ScriptTarget player;
    ItemOwner owner;
    scriptrun_player(&player);
    return owner_of(&player, &owner) ? itemstore_count(&owner, itemfile_find(&s_file, id)) : 0;
}

void inventory_clear(void)
{
    itemstore_new_world((uint32_t)gettime());
}

/* ---- the console ----------------------------------------------------------- */

typedef struct Listing {
    int stacks;
    float weight;
} Listing;

static bool list_one(void *to, int item, int count)
{
    Listing *l = to;
    const ItemRecord *r = &s_file.items[item];
    console_printf("  %d %s (%s)%s", abs(count), s_file.text + r->name, s_file.text + r->spelled,
                   count < 0 ? ", restocked" : "");
    l->stacks++;
    l->weight += (float)abs(count) * r->weight;
    return true;
}

static void cmd_items(int argc, char **argv)
{
    ScriptTarget who;
    ItemOwner owner;
    const char *id = argc > 1 ? argv[1] : "player";
    if (!itemstore_file()) {
        console_print("no items (the log says why)");
        return;
    }
    if (!scriptrun_find(id, &who) || !owner_of(&who, &owner)) {
        console_printf("no %s that can have anything", id);
        return;
    }
    Listing l = { 0 };
    if (!itemstore_each(&owner, list_one, &l)) {
        console_print("no room to work it out: too much has changed hands");
        return;
    }
    console_printf("%s: %d stacks, weighing %.1f", who.object, l.stacks, l.weight);
}

/* ---- start-up --------------------------------------------------------------- */

void inventory_init(void)
{
    console_add_command("items", "items [id]        what the player, or someone else, has",
                        cmd_items);
    size_t size = 0;
    void *file = gamedata_load_kept(ITEMS_NAME, "items", &size);
    if (!file || !itemfile_open(file, size, &s_file)) {
        log_warn("items", "nobody has anything: the pack has no items this version reads (build "
                          "it again with guarconv pack build)");
        return;
    }
    size = itemstore_memory_size(ITEMSTORE_STACKS, ITEMSTORE_STORES);
    if (!itemstore_init(mem2_take((u32)size, "what people have"), size, ITEMSTORE_STACKS,
                        ITEMSTORE_STORES, &s_file, (uint32_t)gettime()))
        log_warn("items", "no room to remember what people have");
    else
        log_info("items", "%d items, %d lists of them, %d who can have some", s_file.item_count,
                 s_file.list_count, s_file.holder_count);
}

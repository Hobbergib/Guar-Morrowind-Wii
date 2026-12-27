#include <stdio.h>
#include <string.h>

#include "core/log.h"
#include "core/pack.h"
#include "game/talking.h"
#include "script/opcodes.h"
#include "script/scriptitems.h"
#include "script/scriptops.h"
#include "world/gmst.h"
#include "world/itemstore.h"

static int32_t pop_int(ScriptRuntime *rt)
{
    if (!scriptvm_need(rt, 1))
        return 0;
    const int32_t v = scriptvm_at(rt, 0)->i;
    scriptvm_pop(rt);
    return v;
}

/* What AddItem and RemoveItem are about. */
typedef struct Dealing {
    ItemOwner who;
    int what, count; /* an item, or a list to pick from */
    bool in_record;  /* it's what everyone of their record starts with */
} Dealing;

/* Coins of any size are pieces of gold here. */
static int find_item(const char *id)
{
    const ItemFile *file = itemstore_file();
    const int what = file ? itemfile_find(file, id) : ITEM_NONE;
    return what == ITEM_NONE || itemfile_is_list(file, what) ? what : file->items[what].kept_as;
}

/* False: there's nothing to do, or the script stopped. */
static bool dealing(ScriptRuntime *rt, ScriptGetRef get, const char *doing, Dealing *out)
{
    ScriptTarget t;
    if (!get(rt, &t, true))
        return false;
    const char *id = scriptops_pop_string(rt);
    const int32_t count = pop_int(rt);
    if (rt->failed || !itemstore_file())
        return false; /* a pack without items: main.c's log says so */
    out->what = find_item(id);
    if (out->what == ITEM_NONE) {
        char message[128];
        snprintf(message, sizeof message, "Failed to %s item '%s': unknown ID", doing, id);
        scriptops_report(rt, message);
        return false;
    }
    out->count = count < 0 ? (uint16_t)count : count;
    if (!out->count)
        return false;
    if (!itemstore_owner(pack_hash(t.object), t.is_player, t.ref, &out->who)) {
        scriptvm_fail(rt, "%s can't hold anything", t.object);
        return false;
    }
    /* A container is its record's till it's opened; and by name it's all of
     * those the game places more than one of. */
    const ItemHolder *h = &itemstore_file()->holders[out->who.holder];
    out->in_record = h->kind == HOLDER_CONTAINER || (get == scriptops_explicit && !t.is_player &&
                                                     (h->flags & HOLDER_PLACED_AGAIN));
    return true;
}

/* "%d %s has been added to your inventory.": in a talk (ShowInDialogueMode_Only). */
static void say(const char *setting, const char *otherwise, int count, int what)
{
    const ItemFile *file = itemstore_file();
    const char *name = itemfile_is_list(file, what) ? "" : file->text + file->items[what].name;
    char text[256];
    size_t at = 0;
    for (const char *p = gmst_string(setting, otherwise); *p && at + 1 < sizeof text; p++) {
        const size_t room = sizeof text - at;
        int wrote = 1;
        if (p[0] != '%' || !p[1])
            text[at] = *p;
        else if (*++p == 's')
            wrote = snprintf(text + at, room, "%s", name);
        else if (*p == 'd' || *p == 'i')
            wrote = snprintf(text + at, room, "%d", count);
        else
            text[at] = *p;
        at += (size_t)wrote < room ? (size_t)wrote : room - 1;
    }
    text[at] = '\0';
    talking_message(text);
}

static void no_room(ScriptRuntime *rt)
{
    scriptops_report(rt,
                     "No room to remember more of what people have: this, or some of it, is lost");
}

static void add_item(ScriptRuntime *rt, ScriptGetRef get)
{
    Dealing d;
    if (!dealing(rt, get, "add", &d))
        return;
    if (d.in_record) {
        if (!itemstore_change_record(d.who.holder, d.what, d.count))
            no_room(rt);
        return;
    }
    if (!itemstore_add(&d.who, d.what, d.count)) {
        no_room(rt);
        return;
    }
    if (!d.who.player)
        return;
    if (d.count == 1)
        say("sNotifyMessage60", "%s has been added to your inventory.", 1, d.what);
    else
        say("sNotifyMessage61", "%d %s has been added to your inventory.", d.count, d.what);
}

static void remove_item(ScriptRuntime *rt, ScriptGetRef get)
{
    Dealing d;
    if (!dealing(rt, get, "remove", &d))
        return;
    if (d.in_record) {
        if (!itemstore_change_record(d.who.holder, d.what, -d.count))
            no_room(rt);
        return;
    }
    const int removed = itemstore_remove(&d.who, d.what, d.count);
    if (removed < 0)
        no_room(rt);
    if (removed <= 0 || !d.who.player)
        return;
    if (removed > 1)
        say("sNotifyMessage63", "%d %s has been removed from your inventory.", removed, d.what);
    else
        say("sNotifyMessage62", "%s has been removed from your inventory.", 1, d.what);
}

static void get_item_count(ScriptRuntime *rt, ScriptGetRef get)
{
    ScriptTarget t;
    const bool on = get(rt, &t, false);
    const char *id = scriptops_pop_string(rt);
    ItemOwner who;
    if (rt->failed)
        return;
    const bool holds = on && itemstore_owner(pack_hash(t.object), t.is_player, t.ref, &who);
    scriptvm_push_int(rt, holds ? itemstore_count(&who, find_item(id)) : 0);
}

#define IMPLICIT_AND_EXPLICIT(name, body)                             \
    static void op_##name(ScriptRuntime *rt, uint32_t arg)            \
    {                                                                 \
        (void)arg;                                                    \
        ScriptGetRef get = scriptops_implicit;                        \
        body;                                                         \
    }                                                                 \
    static void op_##name##_explicit(ScriptRuntime *rt, uint32_t arg) \
    {                                                                 \
        (void)arg;                                                    \
        ScriptGetRef get = scriptops_explicit;                        \
        body;                                                         \
    }

IMPLICIT_AND_EXPLICIT(add_item, add_item(rt, get))
IMPLICIT_AND_EXPLICIT(remove_item, remove_item(rt, get))
IMPLICIT_AND_EXPLICIT(get_item_count, get_item_count(rt, get))

void scriptitems_init(void)
{
    static const struct {
        uint32_t opcode;
        ScriptOpcode run;
    } k_ops[] = {
        { OP_ADD_ITEM, op_add_item },
        { OP_ADD_ITEM_EXPLICIT, op_add_item_explicit },
        { OP_GET_ITEM_COUNT, op_get_item_count },
        { OP_GET_ITEM_COUNT_EXPLICIT, op_get_item_count_explicit },
        { OP_REMOVE_ITEM, op_remove_item },
        { OP_REMOVE_ITEM_EXPLICIT, op_remove_item_explicit },
    };
    for (size_t i = 0; i < sizeof k_ops / sizeof k_ops[0]; i++)
        if (!scriptvm_add(5, k_ops[i].opcode, k_ops[i].run))
            log_error("script", "couldn't add opcode 0x%x", (unsigned)k_ops[i].opcode);
}

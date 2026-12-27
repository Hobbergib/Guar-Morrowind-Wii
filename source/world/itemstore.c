#include <stdlib.h>
#include <string.h>

#include "core/pack.h"
#include "world/itemstore.h"

#define PLAYER_ID "player"

#define NOTHING     0xFFFFu
#define FILE_MAGIC  "GWSI"
#define FILE_VER    1
#define FILE_HEADER 24
#define FILE_STORE  20
#define FILE_STACK  12

typedef enum StoreKind { STORE_PLAYER, STORE_PLACED, STORE_RECORD } StoreKind;

typedef struct Stack {
    int32_t count; /* below 0: a shop's, restocked */
    uint16_t what; /* an item; in a record, a list too */
    uint16_t next;
} Stack;

typedef struct Store {
    uint32_t number; /* the placed one's */
    uint16_t file;
    uint16_t holder;
    uint16_t first, last; /* its stacks, in the order they came */
    uint8_t kind;
    uint8_t reserved[3];
} Store;

_Static_assert(sizeof(Stack) == 8, "Stack");
_Static_assert(sizeof(Store) == 16, "Store");

static const ItemFile *s_file;
static Stack *s_stacks;
static Store *s_stores;
static uint16_t *s_index; /* s_mask + 1 places in s_stores, or NOTHING */
static uint32_t s_stack_capacity, s_store_capacity, s_mask;
static uint32_t s_store_count, s_stack_count; /* in use */
static uint16_t s_free;                       /* the first stack that isn't, in a chain */
static uint32_t s_seed;
static Dice s_dice; /* for what scripts give from lists */
static int s_level = 1;

/* ---- the pool -------------------------------------------------------------- */

/* A power of two, at least twice as many. */
static uint32_t index_entries(uint32_t stores)
{
    uint32_t n = 1;
    while (n < stores * 2u)
        n <<= 1;
    return n;
}

size_t itemstore_memory_size(uint32_t stacks, uint32_t stores)
{
    return stacks * sizeof(Stack) + stores * sizeof(Store) + index_entries(stores) * 2u;
}

static uint32_t mix(uint32_t number, uint32_t more)
{
    uint32_t h = number * 0x9E3779B1u ^ more * 0x85EBCA77u;
    h = (h ^ h >> 15) * 0x2C1B3C6Du;
    return h ^ h >> 13;
}

static bool is(const Store *s, StoreKind kind, int holder, WorldRef ref)
{
    if (s->kind != kind)
        return false;
    return kind == STORE_PLAYER   ? true
           : kind == STORE_RECORD ? s->holder == holder
                                  : s->number == ref.number && s->file == ref.file;
}

static uint32_t home(StoreKind kind, int holder, WorldRef ref)
{
    return (kind == STORE_PLACED ? mix(ref.number, ref.file)
                                 : mix((uint32_t)holder, 1000u + kind)) &
           s_mask;
}

/* Where a store is in the index, or would go. */
static uint32_t place_of(StoreKind kind, int holder, WorldRef ref)
{
    uint32_t i = kind == STORE_PLAYER ? home(kind, 0, ref) : home(kind, holder, ref);
    while (s_index[i] != NOTHING && !is(&s_stores[s_index[i]], kind, holder, ref))
        i = (i + 1u) & s_mask;
    return i;
}

static Store *find(StoreKind kind, int holder, WorldRef ref)
{
    if (!s_index)
        return NULL;
    const uint16_t at = s_index[place_of(kind, holder, ref)];
    return at == NOTHING ? NULL : &s_stores[at];
}

/* An empty one, or NULL when there's no room. Only the last can go again. */
static Store *make(StoreKind kind, int holder, WorldRef ref)
{
    if (s_store_count >= s_store_capacity)
        return NULL;
    Store *s = &s_stores[s_store_count];
    *s = (Store){
        .kind = (uint8_t)kind, .holder = (uint16_t)holder, .first = NOTHING, .last = NOTHING
    };
    if (kind == STORE_PLACED) {
        s->number = ref.number;
        s->file = ref.file;
    }
    s_index[place_of(kind, holder, ref)] = (uint16_t)s_store_count++;
    return s;
}

static bool append(Store *s, int what, int count)
{
    const uint16_t at = s_free;
    if (at == NOTHING)
        return false;
    s_free = s_stacks[at].next;
    s_stack_count++;
    s_stacks[at] = (Stack){ .count = count, .what = (uint16_t)what, .next = NOTHING };
    if (s->last == NOTHING)
        s->first = at;
    else
        s_stacks[s->last].next = at;
    s->last = at;
    return true;
}

/* Takes a stack out: before is the one before it, or NOTHING. */
static void drop(Store *s, uint16_t at, uint16_t before)
{
    const uint16_t next = s_stacks[at].next;
    if (before == NOTHING)
        s->first = next;
    else
        s_stacks[before].next = next;
    if (s->last == at)
        s->last = before;
    s_stacks[at].next = s_free;
    s_free = at;
    s_stack_count--;
}

/* The store made last, with what's in it. */
static void unmake(Store *s)
{
    while (s->first != NOTHING)
        drop(s, s->first, NOTHING);
    const WorldRef ref = { s->number, s->file };
    s_index[place_of(s->kind, s->holder, ref)] = NOTHING; /* nothing came after it */
    s_store_count--;
}

static void empty(void)
{
    memset(s_index, 0xFF, (s_mask + 1u) * sizeof *s_index);
    s_store_count = s_stack_count = 0;
    for (uint32_t i = 0; i < s_stack_capacity; i++)
        s_stacks[i].next = (uint16_t)(i + 1u < s_stack_capacity ? i + 1u : NOTHING);
    s_free = 0;
}

/* ---- what comes of an entry ----------------------------------------------- */

/* addItems and subtractItems: what's restocked stays that. */
static int add_counts(int a, int b)
{
    const int64_t both = (int64_t)abs(a) + abs(b);
    const int sum = both < INT32_MAX ? (int)both : INT32_MAX;
    return a < 0 || b < 0 ? -sum : sum;
}

static int take_counts(int a, int b)
{
    const int left = abs(a) - abs(b);
    return a < 0 || b < 0 ? -left : left;
}

/* addInitialItem, and for scripts addToStore and addRandomToStore. dice NULL:
 * lists give nothing (fillNonRandom). False: to said so. */
static bool give(int what, int count, Dice *dice, bool top, ItemVisit visit, void *to)
{
    if (count == 0 || what == ITEM_NONE)
        return true;
    if (!itemfile_is_list(s_file, what))
        return visit(to, s_file->items[what].kept_as, count);
    if (!dice)
        return true;
    if (top && abs(count) > 1 && s_file->lists[what - s_file->item_count].flags & LIST_EACH) {
        for (int i = abs(count); i > 0; i--)
            if (!give(what, count < 0 ? -1 : 1, dice, true, visit, to))
                return false;
        return true;
    }
    return give(itemfile_pick(s_file, what, s_level, dice), count, dice, false, visit, to);
}

void itemstore_dice(const ItemOwner *who, Dice *out)
{
    dice_seed(out, mix(who->player ? 0 : who->ref.number, who->ref.file) ^ s_seed);
}

/* ContainerStore::fill: what someone starts with, by their record as it is
 * now. */
static void fill(const ItemOwner *who, ItemVisit visit, void *to)
{
    const ItemHolder *h = &s_file->holders[who->holder];
    Dice dice;
    itemstore_dice(who, &dice);
    Dice *const decide = h->kind == HOLDER_CONTAINER ? NULL : &dice;
    const Store *changed = find(STORE_RECORD, who->holder, who->ref);
    if (changed) {
        for (uint16_t i = changed->first; i != NOTHING; i = s_stacks[i].next)
            if (!give(s_stacks[i].what, s_stacks[i].count, decide, true, visit, to))
                return;
        return;
    }
    for (int i = 0; i < h->count; i++) {
        const HolderEntry *e = &s_file->holder_entries[h->first + (uint32_t)i];
        if (!give(e->what, e->count, decide, true, visit, to))
            return;
    }
}

/* ---- someone's things ------------------------------------------------------ */

typedef struct Filling {
    Store *store;
    bool full;
} Filling;

/* addImp: onto a stack of the same, or as a new one; what has a script never
 * stacks (addInitialItemImp). */
static bool put_in(void *to, int item, int count)
{
    Filling *f = to;
    if (s_file->items[item].script) {
        for (int i = abs(count); i > 0 && !f->full; i--)
            f->full = !append(f->store, item, count < 0 ? -1 : 1);
        return !f->full;
    }
    for (uint16_t i = f->store->first; i != NOTHING; i = s_stacks[i].next)
        if (s_stacks[i].what == item) {
            s_stacks[i].count = add_counts(s_stacks[i].count, count);
            return true;
        }
    f->full = !append(f->store, item, count);
    return !f->full;
}

static Store *find_own(const ItemOwner *who)
{
    return find(who->player ? STORE_PLAYER : STORE_PLACED, who->holder, who->ref);
}

/* Their things from now on: what they have till now, kept. NULL: no room. */
static Store *own(const ItemOwner *who)
{
    Store *s = find_own(who);
    if (s || !s_index)
        return s;
    s = make(who->player ? STORE_PLAYER : STORE_PLACED, who->holder, who->ref);
    if (!s)
        return NULL;
    Filling f = { .store = s };
    fill(who, put_in, &f);
    if (!f.full)
        return s;
    unmake(s);
    return NULL;
}

bool itemstore_owner(uint64_t id, bool player, WorldRef ref, ItemOwner *out)
{
    *out = (ItemOwner){ .holder = s_file ? itemfile_holder(s_file, id) : -1, .player = player };
    if (!player)
        out->ref = ref;
    return out->holder >= 0;
}

bool itemstore_has_own(const ItemOwner *who)
{
    return find_own(who) != NULL;
}

typedef struct Counting {
    int item, count;
} Counting;

static bool count_one(void *to, int item, int count)
{
    Counting *c = to;
    if (item == c->item)
        c->count = add_counts(c->count, abs(count));
    return true;
}

static void walk(const Store *s, ItemVisit visit, void *to)
{
    for (uint16_t i = s->first; i != NOTHING; i = s_stacks[i].next)
        if (!visit(to, s_stacks[i].what, s_stacks[i].count))
            return;
}

bool itemstore_each(const ItemOwner *who, ItemVisit visit, void *to)
{
    const bool kept = itemstore_has_own(who);
    Store *s = own(who);
    if (!s)
        return false;
    walk(s, visit, to);
    if (!kept)
        unmake(s); /* it was only for this */
    return true;
}

int itemstore_count(const ItemOwner *who, int item)
{
    Counting c = { .item = item };
    const Store *s = find_own(who);
    if (item == ITEM_NONE)
        return 0;
    if (s)
        walk(s, count_one, &c);
    else if (s_file)
        fill(who, count_one, &c);
    return c.count;
}

bool itemstore_add(const ItemOwner *who, int what, int count)
{
    Filling f = { .store = own(who) };
    return f.store && give(what, count, &s_dice, true, put_in, &f);
}

int itemstore_remove(const ItemOwner *who, int item, int count)
{
    if (!itemstore_count(who, item))
        return 0; /* nothing needs keeping */
    Store *s = own(who);
    if (!s)
        return -1;
    int left = count;
    uint16_t before = NOTHING;
    for (uint16_t i = s->first, next; i != NOTHING && left > 0; i = next) {
        Stack *stack = &s_stacks[i];
        next = stack->next;
        if (stack->what != item) {
            before = i;
        } else if (abs(stack->count) <= left) {
            left -= abs(stack->count);
            drop(s, i, before);
        } else {
            stack->count = take_counts(stack->count, left);
            left = 0;
        }
    }
    return count - left;
}

/* ---- records --------------------------------------------------------------- */

/* A record that says something else now: a copy of what it said. */
static Store *own_record(int holder)
{
    const WorldRef none = { 0 };
    Store *s = find(STORE_RECORD, holder, none);
    if (s || !s_index)
        return s;
    s = make(STORE_RECORD, holder, none);
    const ItemHolder *h = &s_file->holders[holder];
    for (int i = 0; s && i < h->count; i++) {
        const HolderEntry *e = &s_file->holder_entries[h->first + (uint32_t)i];
        if (!append(s, e->what, e->count)) {
            unmake(s);
            return NULL;
        }
    }
    return s;
}

bool itemstore_change_record(int holder, int what, int by)
{
    Store *s = own_record(holder);
    if (!s)
        return false;
    for (uint16_t i = s->first; i != NOTHING; i = s_stacks[i].next) {
        Stack *e = &s_stacks[i];
        if (e->what != what)
            continue;
        const int sign = e->count < 1 ? -1 : 1;
        const int64_t many = (int64_t)e->count * sign + by;
        e->count = sign * (int)(many < 0 ? 0 : many < INT32_MAX ? many : INT32_MAX);
        return true;
    }
    return by <= 0 || append(s, what, by);
}

/* ---- a world ---------------------------------------------------------------- */

bool itemstore_init(void *memory, size_t size, uint32_t stacks, uint32_t stores,
                    const ItemFile *file, uint32_t seed)
{
    if (!memory || !stacks || !stores || stacks > NOTHING || stores > NOTHING ||
        size < itemstore_memory_size(stacks, stores))
        return false;
    s_stacks = memory;
    s_stores = (Store *)(s_stacks + stacks);
    s_index = (uint16_t *)(s_stores + stores);
    s_mask = index_entries(stores) - 1u;
    s_stack_capacity = stacks;
    s_store_capacity = stores;
    s_file = file;
    itemstore_new_world(seed);
    return true;
}

static void give_player_theirs(void)
{
    ItemOwner player;
    if (itemstore_owner(pack_hash(PLAYER_ID), true, (WorldRef){ 0 }, &player))
        own(&player);
}

void itemstore_new_world(uint32_t seed)
{
    if (!s_index)
        return;
    empty();
    s_seed = seed;
    dice_seed(&s_dice, mix(seed, 1));
    give_player_theirs();
}

void itemstore_set_level(int level)
{
    s_level = level;
}

const ItemFile *itemstore_file(void)
{
    return s_file;
}

uint32_t itemstore_stores(void)
{
    return s_store_count;
}

uint32_t itemstore_stacks(void)
{
    return s_stack_count;
}

/* ---- saves -------------------------------------------------------------------- */

static uint8_t *put(uint8_t *p, uint64_t v, int bytes)
{
    for (int i = bytes - 1; i >= 0; i--)
        *p++ = (uint8_t)(v >> (8 * i));
    return p;
}

static uint64_t get(const uint8_t **p, int bytes)
{
    uint64_t v = 0;
    for (int i = 0; i < bytes; i++)
        v = v << 8 | *(*p)++;
    return v;
}

size_t itemstore_write(void *buf, size_t size)
{
    const size_t need =
        FILE_HEADER + s_store_count * (size_t)FILE_STORE + s_stack_count * (size_t)FILE_STACK;
    if (!buf)
        return need;
    if (size < need)
        return 0;
    uint8_t *p = buf;
    memcpy(p, FILE_MAGIC, 4);
    p = put(p + 4, FILE_VER, 2);
    p = put(p, 0, 2);
    p = put(p, s_seed, 4);
    p = put(p, s_dice.state, 4);
    p = put(p, s_store_count, 4);
    p = put(p, s_stack_count, 4);
    for (uint32_t i = 0; i < s_store_count; i++) {
        const Store *s = &s_stores[i];
        uint32_t count = 0;
        for (uint16_t at = s->first; at != NOTHING; at = s_stacks[at].next)
            count++;
        p = put(p, s->number, 4);
        p = put(p, s->file, 2);
        p = put(p, s->kind, 1);
        p = put(p, 0, 1);
        p = put(p, s_file->holders[s->holder].id, 8);
        p = put(p, count, 4);
        for (uint16_t at = s->first; at != NOTHING; at = s_stacks[at].next) {
            p = put(p, itemfile_id(s_file, s_stacks[at].what), 8);
            p = put(p, (uint32_t)s_stacks[at].count, 4);
        }
    }
    return need;
}

/* Whether what follows the header is that many stores with that many
 * stacks. */
static bool adds_up(const uint8_t *p, uint32_t stores, uint32_t stacks)
{
    for (; stores > 0; stores--) {
        const uint8_t kind = p[6];
        p += FILE_STORE - 4;
        const uint32_t count = (uint32_t)get(&p, 4);
        if (kind > STORE_RECORD || count > stacks)
            return false;
        stacks -= count;
        p += count * (size_t)FILE_STACK;
    }
    return stacks == 0;
}

size_t itemstore_read(const void *buf, size_t size)
{
    const uint8_t *p = buf;
    if (!s_index || !p || size < FILE_HEADER || memcmp(p, FILE_MAGIC, 4) != 0)
        return 0;
    p += 4;
    if (get(&p, 2) != FILE_VER)
        return 0;
    p += 2;
    const uint32_t seed = (uint32_t)get(&p, 4), dice = (uint32_t)get(&p, 4);
    const uint32_t stores = (uint32_t)get(&p, 4), stacks = (uint32_t)get(&p, 4);
    if (stores > s_store_capacity || stacks > s_stack_capacity)
        return 0;
    const size_t need = FILE_HEADER + stores * (size_t)FILE_STORE + stacks * (size_t)FILE_STACK;
    if (size < need || !adds_up(p, stores, stacks))
        return 0;
    empty();
    s_seed = seed;
    dice_seed(&s_dice, dice);
    for (uint32_t i = 0; i < stores; i++) {
        WorldRef ref = { .number = (uint32_t)get(&p, 4) };
        ref.file = (uint16_t)get(&p, 2);
        const StoreKind kind = (StoreKind)get(&p, 1);
        p++;
        /* What the pack hasn't any more is left out. */
        const int holder = itemfile_holder(s_file, get(&p, 8));
        Store *s = holder < 0 || find(kind, holder, ref) ? NULL : make(kind, holder, ref);
        for (uint32_t left = (uint32_t)get(&p, 4); left > 0; left--) {
            const int what = itemfile_by_hash(s_file, get(&p, 8));
            const int count = (int32_t)(uint32_t)get(&p, 4);
            const bool fits =
                count != INT32_MIN && /* which abs() can't do */
                (kind == STORE_RECORD || (count != 0 && !itemfile_is_list(s_file, what)));
            if (s && what != ITEM_NONE && fits)
                append(s, what, count);
        }
    }
    if (!find(STORE_PLAYER, 0, (WorldRef){ 0 }))
        give_player_theirs();
    return need;
}

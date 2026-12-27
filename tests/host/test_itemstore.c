/* game/itemfile.c and world/itemstore.c: what a pack's items say, what
 * people and containers have, what happens when there's no room to remember
 * more, and saves. That it does what OpenMW's does is tools/itemref's to
 * check. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "core/pack.h"
#include "world/itemstore.h"

typedef struct Thing {
    const char *id, *kept_as;
    ItemKind kind;
    bool script;
} Thing;

typedef struct Entry {
    const char *what;
    int count; /* or from what level on */
} Entry;

typedef struct Listed {
    const char *id;
    int kind, flags; /* a list's chance of none, or a holder's kind */
    Entry entries[4];
} Listed;

/* Sorts pointers to rows that begin with their ID. */
static int by_id(const void *a, const void *b)
{
    const uint64_t x = pack_hash(**(const char *const *const *)a),
                   y = pack_hash(**(const char *const *const *)b);
    return x < y ? -1 : x > y;
}

static void make_id(Maker *m, const char *id)
{
    const uint64_t h = pack_hash(id);
    make(m, (unsigned)(h >> 32), 4);
    make(m, (unsigned)h, 4);
}

/* What an entry names: things come first, then lists, both by their IDs. */
static unsigned number(const Thing *things, int count, const Listed *lists, int list_count,
                       const char *id)
{
    unsigned before = 0;
    bool thing = false;
    for (int i = 0; i < count; i++)
        thing |= !strcmp(things[i].id, id);
    for (int i = 0; i < count; i++)
        before += !thing || pack_hash(things[i].id) < pack_hash(id);
    for (int i = 0; !thing && i < list_count; i++)
        before += pack_hash(lists[i].id) < pack_hash(id);
    return before;
}

/* Lists or holders (16 bytes each), whose first word is their ID, sorted by
 * it; then what's in them. */
static void make_listed(Maker *m, const Listed *of, int count, unsigned at[2], const Thing *things,
                        int thing_count, const Listed *lists, int list_count, uint8_t *file)
{
    const Listed *sorted[16];
    for (int i = 0; i < count; i++)
        sorted[i] = &of[i];
    qsort(sorted, (size_t)count, sizeof sorted[0], by_id);
    at[0] = (unsigned)(m->at - file);
    unsigned first = 0;
    for (int i = 0; i < count; i++) {
        unsigned entries = 0;
        while (entries < 4 && sorted[i]->entries[entries].what)
            entries++;
        make_id(m, sorted[i]->id);
        make(m, first, 4);
        make(m, entries, 2);
        make(m, (unsigned)sorted[i]->kind, 1);
        make(m, (unsigned)sorted[i]->flags, 1);
        first += entries;
    }
    at[1] = (unsigned)(m->at - file);
    for (int i = 0; i < count; i++)
        for (int e = 0; e < 4 && sorted[i]->entries[e].what; e++) {
            const Entry *one = &sorted[i]->entries[e];
            make(m, number(things, thing_count, lists, list_count, one->what), 2);
            make(m, (unsigned)one->count, 2);
        }
    while ((m->at - file) % 8)
        *m->at++ = 0;
}

static int entries_in(const Listed *of, int count)
{
    int n = 0;
    for (int i = 0; i < count; i++)
        for (int e = 0; e < 4 && of[i].entries[e].what; e++)
            n++;
    return n;
}

/* pack/items.bin for these, as tools/converter/items.py lays it out. */
static size_t make_file(uint8_t *file, const Thing *things, int count, const Listed *lists,
                        int list_count, const Listed *holders, int holder_count)
{
    const Thing *sorted[16];
    for (int i = 0; i < count; i++)
        sorted[i] = &things[i];
    qsort(sorted, (size_t)count, sizeof sorted[0], by_id);
    Maker m = { file + 56 };
    unsigned text = 1;
    for (int i = 0; i < count; i++) {
        make_id(&m, sorted[i]->id);
        make(&m, text, 4); /* it's called what its ID is */
        make(&m, text, 4);
        make(&m, 0x3FC00000u, 4); /* 1.5 */
        make(&m, 7, 4);
        make(&m, sorted[i]->script ? 0x5C215C21u : 0, 4);
        const char *kept = sorted[i]->kept_as ? sorted[i]->kept_as : sorted[i]->id;
        make(&m, number(things, count, lists, list_count, kept), 2);
        make(&m, sorted[i]->kind, 1);
        make(&m, 0, 1);
        text += (unsigned)strlen(sorted[i]->id) + 1;
    }
    unsigned in_lists[2], in_holders[2];
    make_listed(&m, lists, list_count, in_lists, things, count, lists, list_count, file);
    make_listed(&m, holders, holder_count, in_holders, things, count, lists, list_count, file);
    const unsigned text_at = (unsigned)(m.at - file);
    *m.at++ = 0;
    for (int i = 0; i < count; i++)
        make_text(&m, sorted[i]->id);
    const size_t size = (size_t)(m.at - file);
    m.at = file;
    memcpy(m.at, "GITM", 4);
    m.at += 4;
    make(&m, 1, 2);
    make(&m, 0, 2);
    const unsigned sections[6][2] = {
        { 56, (unsigned)count },
        { in_lists[0], (unsigned)list_count },
        { in_lists[1], (unsigned)entries_in(lists, list_count) },
        { in_holders[0], (unsigned)holder_count },
        { in_holders[1], (unsigned)entries_in(holders, holder_count) },
        { text_at, text },
    };
    for (int i = 0; i < 6; i++) {
        make(&m, sections[i][0], 4);
        make(&m, sections[i][1], 4);
    }
    return size;
}

static const Thing k_things[] = {
    { "arrow", NULL, ITEM_WEAPON, false },        { "gold_001", NULL, ITEM_MISC, false },
    { "gold_010", "gold_001", ITEM_MISC, false }, { "key", NULL, ITEM_MISC, true },
    { "ring", NULL, ITEM_CLOTHING, false },
};
static const Listed k_lists[] = {
    { "loot", 0, 0, { { "arrow", 1 }, { "ring", 1 }, { "key", 9 } } },
    { "never", 100, 0, { { "arrow", 1 } } },
};
static const Listed k_holders[] = {
    { "player", HOLDER_NPC, 0, { { "ring", 1 } } },
    { "bob", HOLDER_NPC, 0, { { "arrow", 20 }, { "key", 2 }, { "gold_010", 3 }, { "loot", 1 } } },
    { "shop", HOLDER_NPC, 0, { { "ring", -5 } } },
    { "rat", HOLDER_CREATURE, HOLDER_PLACED_AGAIN, { { "never", 3 } } },
    { "chest", HOLDER_CONTAINER, 0, { { "loot", 2 }, { "arrow", 4 } } },
};
#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))
#define STACKS   16
#define STORES   4

static ItemFile s_file;

static int item(const char *id)
{
    return itemfile_find(&s_file, id);
}

static ItemOwner who(const char *id, unsigned placed)
{
    ItemOwner out;
    const bool player = !strcmp(id, "player");
    CHECK(itemstore_owner(pack_hash(id), player, (WorldRef){ placed, 1 }, &out));
    return out;
}

static int count_of(const char *id, unsigned placed, const char *what)
{
    const ItemOwner owner = who(id, placed);
    return itemstore_count(&owner, item(what));
}

typedef struct Row {
    int item, count;
} Row;

typedef struct Rows {
    int count;
    Row row[64];
} Rows;

static bool next_row(void *to, int what, int count)
{
    Rows *r = to;
    r->row[r->count] = (Row){ what, count };
    return ++r->count < 64;
}

static Rows things_of(const char *id, unsigned placed)
{
    const ItemOwner owner = who(id, placed);
    Rows r;
    memset(&r, 0, sizeof r);
    CHECK(itemstore_each(&owner, next_row, &r));
    return r;
}

static bool is_row(const Rows *r, int i, const char *what, int count)
{
    return i < r->count && r->row[i].item == item(what) && r->row[i].count == count;
}

static void test_file(const uint8_t *file, size_t size)
{
    printf("the pack's file: found by any case, refused when it's cut or another version's\n");
    CHECK(s_file.item_count == 5 && s_file.list_count == 2 && s_file.holder_count == 5);
    CHECK(item("ARROW") == item("arrow") && item("arrow") < 5 && item("loot") >= 5);
    CHECK(item("nothing") == ITEM_NONE && item("bob") == ITEM_NONE);
    CHECK(itemfile_is_list(&s_file, item("loot")) && !itemfile_is_list(&s_file, item("ring")));
    const ItemRecord *ring = &s_file.items[item("ring")];
    CHECK(!strcmp(s_file.text + ring->name, "ring") && ring->weight == 1.5f && ring->value == 7);
    CHECK(ring->kind == ITEM_CLOTHING && ring->kept_as == item("ring") && !ring->script);
    CHECK(s_file.items[item("gold_010")].kept_as == item("gold_001"));
    CHECK(s_file.items[item("key")].script == 0x5C215C21u);
    ItemFile other;
    for (size_t cut = 0; cut < size; cut++) {
        uint8_t *part = malloc(cut ? cut : 1);
        memcpy(part, file, cut);
        CHECK(!itemfile_open(part, cut, &other));
        free(part);
    }
    static _Alignas(8) uint8_t newer[1024];
    memcpy(newer, file, size);
    newer[5] = 2;
    CHECK(!itemfile_open(newer, size, &other) && !other.items);
}

/* A store numbers its holder in 16 bits. */
static void test_many_holders(void)
{
    printf("a file with more holders than can be numbered is refused\n");
    for (unsigned count = 65535; count <= 65536; count++) {
        const size_t size = 56 + 16 * (size_t)count + 1;
        uint8_t *file = calloc(1, (size + 7) & ~(size_t)7);
        Maker m = { file };
        memcpy(m.at, "GITM", 4);
        m.at += 4;
        make(&m, 1, 2);
        make(&m, 0, 2);
        for (unsigned i = 0; i < 6; i++) { /* nothing but holders, and an empty text */
            make(&m, i < 4 ? 56 : 56 + 16 * count, 4);
            make(&m, i == 3 ? count : i == 5, 4);
        }
        for (unsigned i = 0; i < count; i++, m.at += 8) { /* each has nothing */
            make(&m, 0, 4);
            make(&m, i + 1, 4);
        }
        ItemFile many;
        CHECK(itemfile_open(file, size, &many) == (count == 65535));
        free(file);
    }
}

static void test_things(void)
{
    printf("what everyone starts with is their record's, and nothing's kept for it\n");
    CHECK(itemstore_stores() == 1 && itemstore_stacks() == 1); /* the player's */
    CHECK(count_of("player", 0, "ring") == 1 && count_of("player", 0, "key") == 0);
    CHECK(count_of("bob", 1, "gold_001") == 3 && count_of("bob", 1, "gold_010") == 0);
    CHECK(count_of("shop", 2, "ring") == 5 && count_of("chest", 3, "arrow") == 4);
    ItemOwner nobody;
    CHECK(!itemstore_owner(pack_hash("lever"), false, (WorldRef){ 1, 1 }, &nobody));
    Rows r = things_of("shop", 2);
    CHECK(r.count == 1 && is_row(&r, 0, "ring", -5));
    r = things_of("rat", 9);
    CHECK(r.count == 0 && itemstore_stores() == 1);

    printf("a list gives one person the same each time, and others something else\n");
    int rings = 0;
    for (unsigned i = 0; i < 200; i++) {
        const Rows a = things_of("bob", i), b = things_of("bob", i);
        CHECK(a.count >= 4 && !memcmp(&a, &b, sizeof a));
        CHECK(is_row(&a, 1, "key", 1) && is_row(&a, 2, "key", 1) && is_row(&a, 3, "gold_001", 3));
        const int ring = count_of("bob", i, "ring");
        CHECK(is_row(&a, 0, "arrow", ring ? 20 : 21) &&
              (ring ? is_row(&a, 4, "ring", 1) : a.count == 4));
        rings += ring;
    }
    CHECK(rings > 60 && rings < 140 && itemstore_stores() == 1);
    itemstore_set_level(9); /* nothing but a key at that level */
    CHECK(things_of("bob", 1).count == 5 && count_of("bob", 1, "key") == 3);
    itemstore_set_level(1);

    printf("given and taken\n");
    const ItemOwner player = who("player", 0), bob = who("bob", 1), rat = who("rat", 9);
    const int had = count_of("bob", 1, "ring");
    CHECK(itemstore_add(&bob, item("ring"), 2) && itemstore_has_own(&bob));
    CHECK(count_of("bob", 1, "ring") == had + 2 && count_of("bob", 1, "arrow") == 21 - had);
    CHECK(itemstore_remove(&bob, item("ring"), 9) == had + 2 && !count_of("bob", 1, "ring"));
    CHECK(itemstore_remove(&bob, item("key"), 1) == 1 && count_of("bob", 1, "key") == 1);
    CHECK(itemstore_remove(&rat, item("arrow"), 1) == 0 && !itemstore_has_own(&rat));
    CHECK(itemstore_add(&player, item("never"), 5) && things_of("player", 0).count == 1);
    itemstore_set_level(9);
    CHECK(itemstore_add(&player, item("loot"), 1) && count_of("player", 0, "key") == 1);
    itemstore_set_level(1);

    printf("in a record: for everyone of it who's still as they were\n");
    const int chest = who("chest", 3).holder;
    CHECK(itemstore_change_record(chest, item("arrow"), -9) && !count_of("chest", 3, "arrow"));
    CHECK(itemstore_change_record(chest, item("key"), 2) && count_of("chest", 4, "key") == 2);
    CHECK(itemstore_change_record(bob.holder, item("ring"), 4) && count_of("bob", 2, "ring") >= 4);
    CHECK(count_of("bob", 1, "ring") == 0);
    CHECK(itemstore_stores() == 4); /* the player's, bob's, and two records */
    for (int i = 0; i < 3; i++)     /* no more than a number holds, and counted at once */
        CHECK(itemstore_change_record(chest, item("key"), INT32_MAX) &&
              count_of("chest", 5, "key") == INT32_MAX);
}

/* So that nothing's lost, and nobody's left with half of theirs. */
static void test_no_room(void)
{
    printf("no room: refused, and everyone keeps what they had\n");
    itemstore_new_world(5);
    const ItemOwner player = who("player", 0), bob = who("bob", 1), other = who("bob", 2);
    CHECK(itemstore_stacks() == 1 && itemstore_add(&player, item("key"), STACKS - 3));
    CHECK(itemstore_stacks() == STACKS - 2 && !itemstore_add(&bob, item("arrow"), 1));
    CHECK(!itemstore_has_own(&bob) && itemstore_stores() == 1);
    CHECK(itemstore_stacks() == STACKS - 2 && count_of("bob", 1, "key") == 2);
    Rows none = { 0 };
    CHECK(!itemstore_each(&bob, next_row, &none) && !none.count); /* rather than half of it */
    CHECK(!itemstore_change_record(bob.holder, item("arrow"), 1) && itemstore_stores() == 1);
    CHECK(itemstore_add(&player, item("ring"), 3) && count_of("player", 0, "ring") == 4);
    CHECK(!itemstore_add(&player, item("key"), 5) && itemstore_stacks() == STACKS);
    CHECK(count_of("player", 0, "key") == STACKS - 1); /* as many as there was room for */
    CHECK(itemstore_remove(&player, item("key"), 99) == STACKS - 1 && itemstore_stacks() == 1);
    CHECK(itemstore_add(&bob, item("arrow"), 1) && itemstore_add(&other, item("arrow"), 1));
    itemstore_new_world(5);
    for (unsigned i = 1; i < STORES; i++) {
        const ItemOwner shop = who("shop", i);
        CHECK(itemstore_add(&shop, item("ring"), 1) && count_of("shop", i, "ring") == 6);
    }
    const ItemOwner late = who("shop", 50);
    CHECK(!itemstore_add(&late, item("ring"), 1) && count_of("shop", 50, "ring") == 5);
    CHECK(itemstore_remove(&late, item("ring"), 1) == -1 && itemstore_stores() == STORES);
    CHECK(itemstore_remove(&late, item("arrow"), 1) == 0 && count_of("shop", 50, "ring") == 5);
    CHECK(!itemstore_change_record(late.holder, item("ring"), 1));
}

/* Someone given three kinds of things, and a chest that says something else. */
static size_t save_some(uint8_t *saved, size_t room)
{
    itemstore_new_world(6);
    const ItemOwner player = who("player", 0), shop = who("shop", 2);
    CHECK(itemstore_add(&player, item("arrow"), 70000) && itemstore_add(&player, item("key"), 2));
    CHECK(itemstore_remove(&shop, item("ring"), 1) == 1);
    CHECK(itemstore_change_record(who("chest", 3).holder, item("arrow"), 1));
    const size_t size = itemstore_write(NULL, 0);
    CHECK(size == 24 + 3 * 20 + 7 * 12 && !itemstore_write(saved, size - 1));
    CHECK(itemstore_write(saved, room) == size);
    return size;
}

static bool as_saved(void)
{
    const Rows p = things_of("player", 0), s = things_of("shop", 2);
    return p.count == 4 && is_row(&p, 0, "ring", 1) && is_row(&p, 1, "arrow", 70000) &&
           is_row(&p, 2, "key", 1) && is_row(&p, 3, "key", 1) && s.count == 1 &&
           is_row(&s, 0, "ring", -4) && count_of("chest", 8, "arrow") == 5;
}

static void test_saves(uint8_t *memory, size_t room)
{
    printf("saved and loaded\n");
    static uint8_t saved[512], again[512];
    const size_t size = save_some(saved, sizeof saved);
    const Rows bob = things_of("bob", 1);
    itemstore_new_world(77);
    CHECK(!as_saved() && itemstore_stores() == 1);
    for (size_t cut = 0; cut < size; cut++)
        CHECK(!itemstore_read(saved, cut) && itemstore_stores() == 1);
    CHECK(itemstore_read(saved, sizeof saved) == size && as_saved()); /* and what's after it */
    const Rows same = things_of("bob", 1);
    CHECK(!memcmp(&bob, &same, sizeof bob)); /* the seed's saved too */
    CHECK(itemstore_write(again, sizeof again) == size && !memcmp(saved, again, size));
    const ItemOwner player = who("player", 0);
    CHECK(itemstore_add(&player, item("loot"), 1));
    const Rows then = things_of("player", 0);
    CHECK(itemstore_read(saved, size) && itemstore_add(&player, item("loot"), 1));
    const Rows now = things_of("player", 0);
    CHECK(!memcmp(&then, &now, sizeof then)); /* the dice go on from where they were */

    printf("another version's, one with more than fits, or a damaged one is refused\n");
    CHECK(itemstore_read(saved, size) == size);
    const struct {
        int at, value;
    } k_wrong[] = {
        { 0, 'X' }, { 5, 2 },      { 19, STORES + 1 }, { 23, STACKS + 1 }, { 23, 6 },
        { 23, 8 },  { 24 + 6, 3 }, { 24 + 19, 5 },     { 24 + 19, 3 },     { 24 + 16, 1 },
    };
    for (int i = 0; i < COUNT(k_wrong); i++) {
        memcpy(again, saved, sizeof again);
        again[k_wrong[i].at] = (uint8_t)k_wrong[i].value;
        CHECK(!itemstore_read(again, sizeof again) && as_saved());
    }

    printf("someone who's there twice has what's said first; what makes no sense is left out\n");
    memcpy(again, saved, sizeof again);
    uint8_t *shop = again + 24 + 20 + 4 * 12;
    CHECK(shop[3] == 2 && shop[6] == 1 && shop[19] == 1);
    memcpy(shop, again + 24, 16); /* it's the player's now */
    CHECK(itemstore_read(again, sizeof again) == size && itemstore_stores() == 2);
    CHECK(things_of("player", 0).count == 4 && count_of("shop", 2, "ring") == 5);
    memcpy(again, saved, sizeof again);
    memset(again + 24 + 8, 1, 8); /* nobody the pack has: the player has theirs again */
    CHECK(itemstore_read(again, sizeof again) == size && itemstore_stores() == 3);
    CHECK(things_of("player", 0).count == 1 && count_of("shop", 2, "ring") == 4);
    memcpy(again, saved, sizeof again);
    memset(shop + 20 + 8, 0, 4); /* none of it, which nobody has */
    CHECK(itemstore_read(again, sizeof again) == size && things_of("shop", 2).count == 0);
    memcpy(shop + 20 + 8, "\x80\0\0", 4); /* nor -2^31 of it */
    CHECK(itemstore_read(again, sizeof again) == size && things_of("shop", 2).count == 0);
    memcpy(again + 24 + 20, again + 24 + 20 + 3 * 12 + 12 + 20 + 12 + 20, 8); /* a list */
    CHECK(itemstore_read(again, sizeof again) == size && things_of("player", 0).count == 3);

    printf("loaded into a game that hasn't all of it any more\n");
    static const Thing k_fewer[] = { { "ring", NULL, ITEM_CLOTHING, false },
                                     { "arrow", NULL, ITEM_WEAPON, false } };
    static const Listed k_people[] = { { "bob", HOLDER_NPC, 0, { { "arrow", 20 } } },
                                       { "player", HOLDER_NPC, 0, { { "arrow", 2 } } } };
    static _Alignas(8) uint8_t file[1024];
    const size_t made = make_file(file, k_fewer, 2, NULL, 0, k_people, 2);
    CHECK(itemfile_open(file, made, &s_file));
    CHECK(itemstore_init(memory, room, STACKS, STORES, &s_file, 1));
    CHECK(itemstore_read(saved, sizeof saved) == size && itemstore_stores() == 1);
    const Rows left = things_of("player", 0);
    CHECK(left.count == 2 && is_row(&left, 0, "ring", 1) && is_row(&left, 1, "arrow", 70000));
}

/* Files with bytes changed: whatever they say, nothing's read or written
 * outside (the build looks), and what the store says it holds, it does. */
static void test_damage(const uint8_t *file, size_t size, uint8_t *memory, size_t room)
{
    printf("damaged files and saves are never read past their ends\n");
    static uint8_t saved[512];
    CHECK(itemfile_open(memcpy(aligned_alloc(8, 1024), file, size), size, &s_file));
    CHECK(itemstore_init(memory, room, STACKS, STORES, &s_file, 1));
    const size_t wrote = save_some(saved, sizeof saved);
    uint8_t *whole = (uint8_t *)(uintptr_t)s_file.items - 56;
    srand(1);
    int opened = 0, loaded = 0;
    for (int i = 0; i < 40000; i++) {
        uint8_t *hurt = aligned_alloc(8, (size + 7) & ~(size_t)7);
        memcpy(hurt, file, size);
        for (int k = 0; k < 2; k++)
            hurt[(size_t)rand() % size] = (uint8_t)rand();
        uint8_t *save = malloc(wrote);
        memcpy(save, saved, wrote);
        for (int k = 0; k < 2; k++)
            save[(size_t)rand() % wrote] = (uint8_t)rand();
        if (itemfile_open(hurt, size, &s_file) &&
            itemstore_init(memory, room, STACKS, STORES, &s_file, 1)) {
            opened++;
            loaded += itemstore_read(save, wrote) != 0;
            ItemOwner owner;
            for (int h = 0; h < COUNT(k_holders); h++)
                if (itemstore_owner(pack_hash(k_holders[h].id), !h, (WorldRef){ 2, 1 }, &owner)) {
                    itemstore_add(&owner, item("arrow") == ITEM_NONE ? 0 : item("arrow"), 1);
                    itemstore_change_record(owner.holder, 0, 3);
                    itemstore_count(&owner, 1);
                    itemstore_remove(&owner, 0, 2);
                    Rows r = { 0 };
                    itemstore_each(&owner, next_row, &r);
                }
            CHECK(itemstore_write(NULL, 0) ==
                  24 + itemstore_stores() * 20 + itemstore_stacks() * 12);
            CHECK(itemstore_stores() <= STORES && itemstore_stacks() <= STACKS);
        }
        free(save);
        free(hurt);
    }
    CHECK(opened > 1000 && loaded > 1000);
    free(whole);
}

int main(void)
{
    static _Alignas(8) uint8_t file[1024], opened[1024], memory[512];
    const size_t size = make_file(file, k_things, COUNT(k_things), k_lists, COUNT(k_lists),
                                  k_holders, COUNT(k_holders));
    memcpy(opened, file, size); /* opening it turns its numbers round */
    CHECK(size <= sizeof file && itemfile_open(opened, size, &s_file));
    test_file(file, size);
    test_many_holders();

    const size_t need = itemstore_memory_size(STACKS, STORES);
    CHECK(need == STACKS * 8 + STORES * 16 + 8 * 2 && need <= sizeof memory);
    CHECK(!itemstore_file() && !itemstore_init(memory, need - 1, STACKS, STORES, &s_file, 1));
    CHECK(!itemstore_init(memory, need, 0, STORES, &s_file, 1));
    CHECK(!itemstore_init(memory, SIZE_MAX, 65536, STORES, &s_file, 1));
    ItemOwner early;
    CHECK(!itemstore_owner(pack_hash("bob"), false, (WorldRef){ 1, 1 }, &early));
    itemstore_new_world(3); /* before there's a pack: nothing happens */
    CHECK(itemstore_init(memory, need, STACKS, STORES, &s_file, 1) && itemstore_file() == &s_file);
    test_things();
    test_no_room();
    test_saves(memory, need);
    test_damage(file, size, memory, need);
    return check_done("itemstore");
}

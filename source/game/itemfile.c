#include <string.h>

#include "core/pack.h"
#include "game/itemfile.h"

#define VERSION    1
#define LISTS_DEEP 64 /* lists inside lists, for a damaged game's that hold themselves */

/* pack/items.bin's parts, in the order its header lists them. */
enum { ITEMS, LISTS, LIST_ENTRIES, HOLDERS, HOLDER_ENTRIES, TEXT, SECTIONS };

typedef struct Section {
    uint32_t offset, count;
} Section;

typedef struct Header {
    char magic[4];
    uint16_t version, reserved;
    Section sections[SECTIONS];
} Header;

_Static_assert(sizeof(Header) == 56, "Header");
_Static_assert(sizeof(ItemRecord) == 32, "ItemRecord");
_Static_assert(sizeof(ItemList) == 16, "ItemList");
_Static_assert(sizeof(ListEntry) == 4, "ListEntry");
_Static_assert(sizeof(ItemHolder) == 16, "ItemHolder");
_Static_assert(sizeof(HolderEntry) == 4, "HolderEntry");

static const size_t k_sizes[SECTIONS] = {
    [ITEMS] = sizeof(ItemRecord),           [LISTS] = sizeof(ItemList),
    [LIST_ENTRIES] = sizeof(ListEntry),     [HOLDERS] = sizeof(ItemHolder),
    [HOLDER_ENTRIES] = sizeof(HolderEntry), [TEXT] = 1,
};

/* ---- the file's big-endian numbers, on a PC ------------------------------ */

#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define TURN16(x) ((x) = (__typeof__(x))__builtin_bswap16((uint16_t)(x)))
#define TURN32(x) ((x) = (__typeof__(x))__builtin_bswap32((uint32_t)(x)))
#define TURN64(x) ((x) = __builtin_bswap64(x))
#else
#define TURN16(x) ((void)(x))
#define TURN32(x) ((void)(x))
#define TURN64(x) ((void)(x))
#endif

static void turn_float(float *x)
{
    uint32_t bits;
    memcpy(&bits, x, 4);
    TURN32(bits);
    memcpy(x, &bits, 4);
}

static void turn(void *const at[SECTIONS], const uint32_t count[SECTIONS])
{
    ItemRecord *items = at[ITEMS];
    for (uint32_t i = 0; i < count[ITEMS]; i++) {
        TURN64(items[i].id);
        TURN32(items[i].name);
        TURN32(items[i].spelled);
        turn_float(&items[i].weight);
        TURN32(items[i].value);
        TURN32(items[i].script);
        TURN16(items[i].kept_as);
    }
    ItemList *lists = at[LISTS];
    for (uint32_t i = 0; i < count[LISTS]; i++) {
        TURN64(lists[i].id);
        TURN32(lists[i].first);
        TURN16(lists[i].count);
    }
    ListEntry *entries = at[LIST_ENTRIES];
    for (uint32_t i = 0; i < count[LIST_ENTRIES]; i++) {
        TURN16(entries[i].what);
        TURN16(entries[i].level);
    }
    ItemHolder *holders = at[HOLDERS];
    for (uint32_t i = 0; i < count[HOLDERS]; i++) {
        TURN64(holders[i].id);
        TURN32(holders[i].first);
        TURN16(holders[i].count);
    }
    HolderEntry *held = at[HOLDER_ENTRIES];
    for (uint32_t i = 0; i < count[HOLDER_ENTRIES]; i++) {
        TURN16(held[i].what);
        TURN16(held[i].count);
    }
}

/* ---- opening it ----------------------------------------------------------- */

static bool in_order(uint64_t before, uint64_t id, uint32_t i)
{
    return i == 0 || before < id;
}

/* Whether everything the file points at is in it. */
static bool sound(const ItemFile *f, const uint32_t count[SECTIONS])
{
    const uint32_t known = count[ITEMS] + count[LISTS];
    if (known >= ITEM_NONE || count[HOLDERS] > UINT16_MAX || !count[TEXT] ||
        f->text[count[TEXT] - 1] != '\0')
        return false;
    for (uint32_t i = 0; i < count[ITEMS]; i++) {
        const ItemRecord *r = &f->items[i];
        if (r->name >= count[TEXT] || r->spelled >= count[TEXT] || r->kept_as >= count[ITEMS] ||
            r->kind >= ITEM_KINDS || !in_order(i ? r[-1].id : 0, r->id, i))
            return false;
    }
    for (uint32_t i = 0; i < count[LISTS]; i++) {
        const ItemList *l = &f->lists[i];
        if (l->first > count[LIST_ENTRIES] || l->count > count[LIST_ENTRIES] - l->first ||
            !in_order(i ? l[-1].id : 0, l->id, i))
            return false;
    }
    for (uint32_t i = 0; i < count[LIST_ENTRIES]; i++)
        if (f->list_entries[i].what >= known && f->list_entries[i].what != ITEM_NONE)
            return false;
    for (uint32_t i = 0; i < count[HOLDERS]; i++) {
        const ItemHolder *h = &f->holders[i];
        if (h->first > count[HOLDER_ENTRIES] || h->count > count[HOLDER_ENTRIES] - h->first ||
            h->kind > HOLDER_NPC || !in_order(i ? h[-1].id : 0, h->id, i))
            return false;
    }
    for (uint32_t i = 0; i < count[HOLDER_ENTRIES]; i++)
        if (f->holder_entries[i].what >= known)
            return false;
    return true;
}

bool itemfile_open(void *data, size_t size, ItemFile *out)
{
    memset(out, 0, sizeof *out);
    Header *h = data;
    if (!data || size < sizeof *h || memcmp(h->magic, "GITM", 4) != 0)
        return false;
    TURN16(h->version);
    if (h->version != VERSION)
        return false;
    void *at[SECTIONS];
    uint32_t count[SECTIONS];
    size_t end = sizeof *h; /* one after the other, so that none is turned round twice */
    for (int i = 0; i < SECTIONS; i++) {
        TURN32(h->sections[i].offset);
        TURN32(h->sections[i].count);
        const uint32_t offset = h->sections[i].offset;
        count[i] = h->sections[i].count;
        if (offset < end || offset > size || offset % 8 ||
            count[i] > (size - offset) / k_sizes[i] || count[i] > INT32_MAX)
            return false;
        at[i] = (uint8_t *)data + offset;
        end = offset + count[i] * k_sizes[i];
    }
    turn(at, count);
    *out = (ItemFile){
        .items = at[ITEMS],
        .lists = at[LISTS],
        .holders = at[HOLDERS],
        .list_entries = at[LIST_ENTRIES],
        .holder_entries = at[HOLDER_ENTRIES],
        .text = at[TEXT],
        .item_count = (int)count[ITEMS],
        .list_count = (int)count[LISTS],
        .holder_count = (int)count[HOLDERS],
    };
    if (sound(out, count))
        return true;
    memset(out, 0, sizeof *out);
    return false;
}

/* ---- looking things up ----------------------------------------------------- */

/* Rows of any kind, which all begin with their ID: the one with this. */
static int search(const void *rows, int count, size_t size, uint64_t id)
{
    int low = 0, high = count;
    while (low < high) {
        const int middle = low + (high - low) / 2;
        const uint64_t there = *(const uint64_t *)((const uint8_t *)rows + (size_t)middle * size);
        if (there == id)
            return middle;
        if (there < id)
            low = middle + 1;
        else
            high = middle;
    }
    return -1;
}

int itemfile_by_hash(const ItemFile *file, uint64_t id)
{
    int i = search(file->items, file->item_count, sizeof *file->items, id);
    if (i >= 0)
        return i;
    i = search(file->lists, file->list_count, sizeof *file->lists, id);
    return i >= 0 ? file->item_count + i : ITEM_NONE;
}

int itemfile_find(const ItemFile *file, const char *id)
{
    return itemfile_by_hash(file, pack_hash(id));
}

bool itemfile_is_list(const ItemFile *file, int what)
{
    return what >= file->item_count && what < file->item_count + file->list_count;
}

uint64_t itemfile_id(const ItemFile *file, int what)
{
    return itemfile_is_list(file, what) ? file->lists[what - file->item_count].id
                                        : file->items[what].id;
}

int itemfile_holder(const ItemFile *file, uint64_t id)
{
    return search(file->holders, file->holder_count, sizeof *file->holders, id);
}

/* ---- the random lists ------------------------------------------------------ */

int itemfile_pick(const ItemFile *file, int list, int level, Dice *dice)
{
    int what = list;
    for (int deep = 0; deep < LISTS_DEEP; deep++) {
        const ItemList *l = &file->lists[what - file->item_count];
        const ListEntry *entries = &file->list_entries[l->first];
        if (dice_roll(dice, 100) < l->chance_none)
            return ITEM_NONE;
        int highest = 0, candidates = 0;
        for (int i = 0; i < l->count; i++)
            if (entries[i].level > highest && entries[i].level <= level)
                highest = entries[i].level;
        const bool all = l->flags & LIST_ALL_LEVELS;
        for (int i = 0; i < l->count; i++)
            candidates += entries[i].level <= level && (all || entries[i].level == highest);
        if (!candidates)
            return ITEM_NONE;
        int left = (int)dice_roll(dice, (uint32_t)candidates);
        for (int i = 0; i < l->count; i++) {
            if (entries[i].level > level || (!all && entries[i].level != highest) || left-- > 0)
                continue;
            what = entries[i].what;
            break;
        }
        if (!itemfile_is_list(file, what))
            return what; /* or nothing the pack knows, which gives nothing */
    }
    return ITEM_NONE;
}

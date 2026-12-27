/*
 * itemfile.h - the game's items as the converter lays them out (tools/
 * converter/items.py; docs/formats.md, "Items"): every item there is, the
 * random lists of them (levelled lists), and what each person, creature and
 * container starts with.
 *
 * Items and lists are numbered together, the lists after the items: what an
 * entry names is one or the other.
 *
 * Plain C, tested on a PC beside OpenMW's own code (tools/itemref). Memory:
 * the file's, which the caller holds (440 KB for the game); it's used where
 * it is (on a PC, whose numbers are the other way round, turned round in
 * place).
 */
#ifndef GUAR_GAME_ITEMFILE_H
#define GUAR_GAME_ITEMFILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/dice.h"

#define ITEM_NONE 0xFFFF /* nothing the pack knows */

/* In the order OpenMW's ContainerStore keeps them. */
typedef enum ItemKind {
    ITEM_POTION,
    ITEM_APPARATUS,
    ITEM_ARMOR,
    ITEM_BOOK,
    ITEM_CLOTHING,
    ITEM_INGREDIENT,
    ITEM_LIGHT,
    ITEM_LOCKPICK,
    ITEM_MISC,
    ITEM_PROBE,
    ITEM_REPAIR,
    ITEM_WEAPON,
    ITEM_KINDS
} ItemKind;

typedef struct ItemRecord {
    uint64_t id;            /* pack_hash of it */
    uint32_t name, spelled; /* in the text: what it's called, and its ID */
    float weight;
    int32_t value;
    uint32_t script;  /* its name's hash; 0: none */
    uint16_t kept_as; /* another item once someone has it (coins: gold_001), or itself */
    uint8_t kind;
    uint8_t reserved;
} ItemRecord;

#define LIST_EACH       0x01 /* several of it: each picked for itself (ESM::ItemLevList) */
#define LIST_ALL_LEVELS 0x02 /* from all levels up to the player's, not just the nearest */

typedef struct ItemList {
    uint64_t id;
    uint32_t first;
    uint16_t count;
    uint8_t chance_none; /* in 100 */
    uint8_t flags;
} ItemList;

typedef struct ListEntry {
    uint16_t what, level;
} ListEntry;

typedef enum HolderKind { HOLDER_CONTAINER, HOLDER_CREATURE, HOLDER_NPC } HolderKind;

#define HOLDER_PLACED_AGAIN 0x01 /* a person or creature the game places more than once */

typedef struct ItemHolder {
    uint64_t id;
    uint32_t first;
    uint16_t count;
    uint8_t kind, flags;
} ItemHolder;

typedef struct HolderEntry {
    uint16_t what;
    int16_t count; /* below 0: a shop's, restocked */
} HolderEntry;

typedef struct ItemFile {
    const ItemRecord *items; /* these three sorted by id */
    const ItemList *lists;
    const ItemHolder *holders;
    const ListEntry *list_entries;
    const HolderEntry *holder_entries;
    const char *text;
    int item_count, list_count, holder_count;
} ItemFile;

/* False if it isn't one this version reads, or it's damaged. data: 8-byte
 * aligned. */
bool itemfile_open(void *data, size_t size, ItemFile *out);

/* An item or a list by its ID (any case) or its ID's hash, or ITEM_NONE. */
int itemfile_find(const ItemFile *file, const char *id);
int itemfile_by_hash(const ItemFile *file, uint64_t id);
bool itemfile_is_list(const ItemFile *file, int what);
uint64_t itemfile_id(const ItemFile *file, int what); /* the hash */

/* A person's, creature's or container's place among the holders, or -1. */
int itemfile_holder(const ItemFile *file, uint64_t id);

/* getLevelledItem (apps/openmw/mwmechanics/levelledlist.cpp): an item from a
 * list for a player of that level, or ITEM_NONE. */
int itemfile_pick(const ItemFile *file, int list, int level, Dice *dice);

#endif

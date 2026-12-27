/*
 * itemstore.h - who has what: OpenMW's ContainerStore (apps/openmw/mwworld/
 * containerstore.cpp) for the player and every person, creature and
 * container (game/itemfile.h says what each starts with).
 *
 * The player's things are kept from the start. Anyone else's only once a
 * script has given them something or taken it: till then they have what
 * their record says, and what comes of its random lists is decided by dice
 * that fall the same way each time it's asked for the same one. (OpenMW
 * picks when it first loads them, and keeps what came up.)
 *
 * What a script puts in a container goes into the record, for all of its
 * kind, as in OpenMW until the player has opened it (Phase 10); so does
 * what it gives someone by name when the game places more than one of them.
 *
 * Plain C, tested on a PC (tests/host/test_itemstore.c, and beside OpenMW's
 * own code: tools/itemref). The caller gives it its memory: MEM2 on the Wii
 * (game/inventory.c), once; what doesn't fit is refused. Not thread safe:
 * the main loop alone uses it.
 */
#ifndef GUAR_WORLD_ITEMSTORE_H
#define GUAR_WORLD_ITEMSTORE_H

#include "game/itemfile.h"
#include "world/worldstate.h"

#define ITEMSTORE_STACKS 32768 /* an item someone has, however many of it */
#define ITEMSTORE_STORES 4096  /* people and containers whose things have changed */

/* Whose things: by their record, and which of those the game places. */
typedef struct ItemOwner {
    int holder; /* the record's place in the file */
    bool player;
    WorldRef ref; /* not the player's */
} ItemOwner;

size_t itemstore_memory_size(uint32_t stacks, uint32_t stores);

/* Starts a new world, in memory of at least itemstore_memory_size() bytes,
 * 4-byte aligned; the file stays open. False: no memory, or too many (65,535
 * of each at most). */
bool itemstore_init(void *memory, size_t size, uint32_t stacks, uint32_t stores,
                    const ItemFile *file, uint32_t seed);

/* A new world: nobody has other things than their record says. seed decides
 * what comes of the random lists. */
void itemstore_new_world(uint32_t seed);
void itemstore_set_level(int level); /* the player's, for the lists: 1 at first */

const ItemFile *itemstore_file(void); /* NULL: the pack has no items */

/* Someone's record (its ID's hash) and which one they are. False: they
 * can't have things. */
bool itemstore_owner(uint64_t id, bool player, WorldRef ref, ItemOwner *out);

/* How many of an item someone has. A container's random lists don't count
 * until it's opened. */
int itemstore_count(const ItemOwner *who, int item);

/* Gives someone an item, or what comes of a list. False: there's no room for
 * it, or for all of it. */
bool itemstore_add(const ItemOwner *who, int what, int count);

/* Takes that many from someone, or as many as they have: returns how many,
 * or -1 (nothing taken) when there's no room to keep what they've left. */
int itemstore_remove(const ItemOwner *who, int item, int count);

/* Changes what a record says it starts with (OpenMW's modifyBaseInventory).
 * False: no room. */
bool itemstore_change_record(int holder, int what, int by);

/* Each stack someone has, in the order they got them (count below 0: a
 * shop's, restocked), until one returns false. False: no room to work it
 * out. */
typedef bool (*ItemVisit)(void *to, int item, int count);
bool itemstore_each(const ItemOwner *who, ItemVisit visit, void *to);

/* The dice that decide what comes of someone's lists, and whether what they
 * have is kept by now (tools/itemref asks). */
void itemstore_dice(const ItemOwner *who, Dice *out);
bool itemstore_has_own(const ItemOwner *who);

/* How many people's and containers' things are kept, and in how many
 * stacks. */
uint32_t itemstore_stores(void);
uint32_t itemstore_stacks(void);

/* Writes them to buf in a fixed big-endian format (docs/formats.md, "World
 * state"), returning the size, or 0 if buf is too small (NULL asks for the
 * size); replaces them with those in buf, returning how much of it they
 * took, or 0 (nothing changed) if it isn't that, is damaged, or holds more
 * than fits. */
size_t itemstore_write(void *buf, size_t size);
size_t itemstore_read(const void *buf, size_t size);

#endif

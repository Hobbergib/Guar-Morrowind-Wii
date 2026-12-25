/*
 * worldstate.h - what has changed in the world since the game began: placed
 * objects disabled, deleted, or moved. A cell looks the same when the player
 * comes back to it, and a save stores these changes (Phase 10).
 *
 * Objects are named as Morrowind and OpenMW name them: the content file
 * that created the object (its place in the pack's load order, pack/info.txt)
 * and the object's number in that file. The converter writes both into each
 * cell file (.gcl, docs/formats.md), so the name survives plugins being
 * added or reordered once saves map file names (Phase 10).
 *
 * One change per object holds all of its changes. The pool has a fixed
 * capacity: a change that doesn't fit is refused (the caller says so to the
 * player), never made by dropping an older one, and worldstate_nearly_full()
 * turns true at 90%. Lookup is a hash table with linear probing; removing a
 * change (an object enabled again where it started) shifts its neighbors
 * back, so there are no tombstones and lookups stay short.
 *
 * Plain C with no libogc dependency, so it's tested on a PC. The caller
 * gives it its memory (world/worldsave.c: MEM2 on the Wii). Not thread
 * safe: the main loop alone uses it.
 */
#ifndef GUAR_WORLD_WORLDSTATE_H
#define GUAR_WORLD_WORLDSTATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WORLDSTATE_CAPACITY 64000

/* An object's flags (WorldChange.flags). */
#define WS_DISABLED  0x0001 /* not drawn, as a script's Disable does */
#define WS_DELETED   0x0002 /* gone for good (picked up, destroyed) */
#define WS_MOVED     0x0004 /* placed elsewhere: WorldChange.placement */
#define WS_ELSEWHERE 0x0008 /* moved to another cell: gone from its own (world/away.h) */
#define WS_INVERSE   0x0010 /* turned by a script: OpenMW's inverse order (World::rotateObject) */
#define WS_HOME      0x0020 /* an actor that wanders: from where, WorldChange.home */
#define WS_GONE      (WS_DELETED | WS_ELSEWHERE) /* not among its own cell's objects any more */

typedef struct WorldRef {
    uint32_t number; /* in the content file that created it */
    uint16_t file;   /* that file's place in the load order */
} WorldRef;

/* Where a moved object is now, as a reference's DATA and XSCL give it:
 * position, rotation (radians, Morrowind's order), and scale. */
typedef struct WorldPlacement {
    float pos[3];
    float rot[3];
    float scale;
} WorldPlacement;

typedef struct WorldChange {
    uint32_t number;
    uint16_t file;
    uint16_t flags;
    WorldPlacement placement; /* when WS_MOVED */
    float home[3];            /* when WS_HOME; later, for others: a lock, a count */
} WorldChange;                /* 48 bytes */

typedef enum WorldResult {
    WS_OK,
    WS_FULL, /* refused: no room for another object's change */
} WorldResult;

/* The memory the pool needs for a capacity (the changes and the index). */
size_t worldstate_memory_size(uint32_t capacity);

/* Starts empty, in memory of at least worldstate_memory_size(capacity)
 * bytes, 4-byte aligned. False if capacity is 0 or over 65535. */
bool worldstate_init(void *memory, size_t size, uint32_t capacity);

/* Forgets every change (a new game). */
void worldstate_clear(void);

/* The object's change, or NULL if it has none. Valid until the next
 * change to the pool. */
const WorldChange *worldstate_find(WorldRef ref);

/* Sets or clears flags (WS_DISABLED, WS_DELETED); clearing the last flag
 * removes the object's change. */
WorldResult worldstate_set_flags(WorldRef ref, uint16_t flags, bool on);

/* Records where the object is now (sets WS_MOVED). Where it already was:
 * no change. */
WorldResult worldstate_move(WorldRef ref, const WorldPlacement *placement);

/* Puts the object back where its cell placed it (clears WS_MOVED, and
 * WS_HOME: it's home again). */
void worldstate_unmove(WorldRef ref);

/* Records where an actor wanders from (sets WS_HOME), as OpenMW's saves
 * keep AiWander's mInitialActorPosition: it may be somewhere else by now,
 * and goes on wandering there. */
WorldResult worldstate_set_home(WorldRef ref, const float home[3]);

/* How many objects have changes, and the capacity. */
uint32_t worldstate_count(void);
uint32_t worldstate_capacity(void);
bool worldstate_nearly_full(void); /* 90% or more */

/* Counts every change to the pool, so a cell can tell whether to look at
 * its objects again (scene/cell.h). Never 0. */
uint32_t worldstate_generation(void);

/* Which objects changed since an earlier generation, into out (room for
 * WORLDSTATE_RECENT), each once: how many, or -1 when that isn't known any
 * more (too many since, or all of them: cleared, loaded) or generation is
 * 0. So a cell a script moves something in every frame needn't look at all
 * of its objects again. */
#define WORLDSTATE_RECENT 16
int worldstate_changed_since(uint32_t generation, WorldRef out[WORLDSTATE_RECENT]);

/* The longest run of index entries a lookup walks (for tests and the
 * debug "ws" command). */
uint32_t worldstate_longest_probe(void);

/* Writes the changes to buf in a fixed big-endian format (docs/formats.md,
 * "World state"), returning the size, or 0 if buf is too small (NULL asks
 * for the size). */
size_t worldstate_write(void *buf, size_t size);

/* Replaces the pool's changes with those in buf. False (pool unchanged) if
 * buf isn't a world state, is damaged, or holds more than fits. */
bool worldstate_read(const void *buf, size_t size);

#endif

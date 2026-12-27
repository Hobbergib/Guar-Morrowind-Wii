/*
 * away.h - the creatures and people that have left the cell that placed
 * them: who followed the player through a door or a long way over land, who
 * was sent to another cell by a script (PositionCell). OpenMW moves an
 * object from its cell's list to the other's (CellStore::moveTo), as all its
 * cells are in memory; here a cell's file says who's in it, so for each of
 * these a record keeps that part of its file (scene/cellpart.h) and which
 * cell it's in. Exactly where it is there, and that its own cell hasn't got
 * it any more (WS_ELSEWHERE), is the world state's (world/worldstate.h).
 *
 * A record stays where it is in memory until it's removed, so one that's
 * alive can use the file in it. One that doesn't fit is refused (the caller
 * says so), never made by dropping another.
 *
 * Plain C with no libogc dependency, so it's tested on a PC. The caller
 * gives it its memory (world/worldsave.c: MEM2 on the Wii). Main loop only.
 */
#ifndef GUAR_WORLD_AWAY_H
#define GUAR_WORLD_AWAY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "world/worldstate.h"

#define AWAY_CAPACITY 128
#define AWAY_FILE     1408 /* bytes: the game's longest is about half that */

/* A cell: an interior by its name, or the exterior at x, y. */
typedef struct AwayPlace {
    bool inside;
    int16_t x, y;
    char name[128];
} AwayPlace;

typedef struct AwayActor {
    _Alignas(32) uint8_t file[AWAY_FILE]; /* its part of its cell's file */
    uint32_t size;                        /* of that */
    WorldRef ref;
    bool used;
    AwayPlace home, at; /* the cell that placed it, and the one it's in */
} AwayActor;

size_t away_memory_size(uint32_t capacity);

/* Starts empty, in memory of at least away_memory_size(capacity) bytes,
 * 32-byte aligned. */
bool away_init(void *memory, size_t size, uint32_t capacity);
void away_clear(void);
uint32_t away_count(void);

/* The actor's record, or NULL. */
AwayActor *away_find(WorldRef ref);

/* Its record, a new one (all zeros but for whose it is) if it has none, or
 * NULL: no room. */
AwayActor *away_add(WorldRef ref);
void away_remove(AwayActor *actor);

/* Each in turn: the first after one, or of all (NULL); NULL: no more. */
AwayActor *away_next(const AwayActor *after);

bool away_same_place(const AwayPlace *a, const AwayPlace *b);

/* Writes the records to buf in a fixed big-endian format (docs/formats.md,
 * "Away"), returning the size, or 0 if buf is too small (NULL asks for the
 * size); replaces them with those in buf, returning how much of it they
 * took, or 0 (nothing changed) if it isn't that, is damaged, or holds more
 * than fits. */
size_t away_write(void *buf, size_t size);
size_t away_read(const void *buf, size_t size);

#endif

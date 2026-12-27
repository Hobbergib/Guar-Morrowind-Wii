/*
 * orders.h - what actors are at, for while their cells aren't loaded and for
 * saves: the AI package a script gave one (AIWander, AITravel, AIFollow,
 * AIEscort), which it keeps to wherever it is, or how far it has got with
 * its own (those of its record). OpenMW keeps every actor's AiSequence;
 * here only those that say something else than the actor's record, or that
 * follow someone, have an order. SetHello's setting (how near they greet the
 * player) is kept with them.
 *
 * Objects are named as in the world state (world/worldstate.h). An order
 * stays where it is in memory until all are forgotten, so what a live actor
 * was told can point into it. One that doesn't fit is refused (the caller
 * says so), never made by dropping an older one.
 *
 * Plain C with no libogc dependency, so it's tested on a PC. The caller
 * gives it its memory (world/worldsave.c: MEM2 on the Wii). Main loop only.
 */
#ifndef GUAR_WORLD_ORDERS_H
#define GUAR_WORLD_ORDERS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ai/package.h"
#include "world/worldstate.h"

#define ORDERS_CAPACITY 1024 /* the game's scripts tell a few hundred actors what to do */

typedef struct WorldOrder {
    WorldRef ref;
    uint16_t hello; /* its Hello setting, plus 1, if a script gave it one; 0: its record's */
    bool waiting;   /* only that is known: it's as its record begins */
    bool told;      /* a script's package, below; else its own */
    /* Its own: whose turn it is, and those it's done with for good (bits). */
    uint8_t first;
    uint16_t gone;
    /* The script's. kind: AI_NONE once it's over. target and cell point to
     * the texts here. */
    AiPackage package;
    float hours_left; /* of the package it's at */
    uint32_t number;  /* AiTask's, of who follows; 0: none. Not saved: OpenMW counts anew too */
    bool spotted;     /* it has seen whom it follows */
    char target[33];  /* an ID has up to 32 characters */
    char cell[65];    /* and a cell's name 63 */
} WorldOrder;

size_t orders_memory_size(uint32_t capacity);

/* Starts empty, in memory of at least orders_memory_size(capacity) bytes,
 * 8-byte aligned. */
bool orders_init(void *memory, size_t size, uint32_t capacity);
void orders_clear(void);
uint32_t orders_count(void);

/* The actor's order, or NULL. */
const WorldOrder *orders_find(WorldRef ref);

/* A script gives it a package: the order, whose package has its texts kept
 * here. NULL: no room. */
const WorldOrder *orders_tell(WorldRef ref, const AiPackage *package);

/* A script gives it another Hello setting. False: no room. */
bool orders_set_hello(WorldRef ref, int hello);

/* How far it is: with what it was told, if it was (over: it has done it), or
 * with its own. number: as above. False: no room. */
bool orders_progress(WorldRef ref, bool over, uint8_t first, uint16_t gone, float hours_left,
                     bool spotted, uint32_t number);

/* Writes the orders to buf in a fixed big-endian format (docs/formats.md,
 * "Orders"), returning the size, or 0 if buf is too small (NULL asks for the
 * size); replaces them with those in buf, returning how much of it they
 * took, or 0 (nothing changed) if it isn't that, is damaged, or holds more
 * than fits. */
size_t orders_write(void *buf, size_t size);
size_t orders_read(const void *buf, size_t size);

#endif

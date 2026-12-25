/*
 * worldsave.h - the world state's pool on the Wii (world/worldstate.h holds
 * the logic): taken from MEM2 at start-up, with the "ws" console command,
 * and the player's side of a refused change.
 *
 * Memory: worldstate_memory_size(WORLDSTATE_CAPACITY) from MEM2 once at
 * start-up (64,000 changes: 3,000 KB, and a 256 KB index), and the actors'
 * orders' (world/orders.h: 1,024, 160 KB). "ws save" and "ws load" (debug),
 * both in one file, use a buffer from the heap while they run.
 */
#ifndef GUAR_WORLD_WORLDSAVE_H
#define GUAR_WORLD_WORLDSAVE_H

#include <stdbool.h>

#include "world/worldstate.h"

/* Takes the pool from MEM2 and adds the "ws" command. Call during
 * start-up, with the other MEM2 blocks. */
void worldsave_init(void);

/* Whether a change was made: logs a refusal (WS_FULL) for the console and
 * the log, and warns once when the pool passes 90%. what: "disable it". */
bool worldsave_check(WorldResult result, const char *what);

#endif

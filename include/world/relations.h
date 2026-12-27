/*
 * relations.h - what's between the player and each person and creature that
 * OpenMW's saves keep with them: how much they like the player of their own
 * accord (NpcStats::getBaseDisposition; race, factions and fame come on top,
 * game/dialoguefilter.h), and whether the two have talked
 * (CreatureStats::hasTalkedToPlayer).
 *
 * Someone nothing has happened to isn't here: they're as their record says.
 *
 * Plain C, tested on a PC (tests/host/test_relations.c). The caller gives it
 * its memory: MEM2 on the Wii (world/worldsave.c).
 */
#ifndef GUAR_WORLD_RELATIONS_H
#define GUAR_WORLD_RELATIONS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "world/worldstate.h"

#define RELATIONS_CAPACITY 4096 /* the game places some 2,700 people */

size_t relations_memory_size(uint32_t capacity);

/* Starts empty, in memory of at least relations_memory_size(capacity) bytes,
 * 4-byte aligned. */
bool relations_init(void *memory, size_t size, uint32_t capacity);
void relations_clear(void);
uint32_t relations_count(void);

/* How much someone likes the player; record: what their record says, when
 * nothing has changed it. Setting it is false when there's no room. */
int relations_disposition(WorldRef ref, int record);
bool relations_set_disposition(WorldRef ref, int disposition);

bool relations_have_talked(WorldRef ref);
bool relations_talked(WorldRef ref); /* they have now; false: no room */

/* Writes them to buf in a fixed big-endian format (docs/formats.md,
 * "Relations"), returning the size, or 0 if buf is too small (NULL asks for
 * the size); replaces them with those in buf, returning how much of it they
 * took, or 0 (nothing changed) if it isn't that, is damaged, or holds more
 * than fits. */
size_t relations_write(void *buf, size_t size);
size_t relations_read(const void *buf, size_t size);

#endif

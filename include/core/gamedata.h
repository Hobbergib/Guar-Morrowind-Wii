/*
 * gamedata.h - the converted game data the engine reads.
 *
 * It comes from the pack, guar/data/guar.pak (core/pack.h), when there is
 * one. Otherwise it comes from loose files in guar/data, which is what
 * `guarconv mesh convert` writes. If both exist, the pack wins. Names are
 * paths in the data folder: "meshes/o/contain_barrel_01.gmd".
 */
#ifndef GUAR_CORE_GAMEDATA_H
#define GUAR_CORE_GAMEDATA_H

#include <stdbool.h>
#include <stddef.h>

#include "core/arena.h"

/* Opens the pack if there is one. Call after storage_init(). */
void gamedata_init(void);
void gamedata_shutdown(void);

bool gamedata_from_pack(void);

/* Reads a file into the arena, 32-byte aligned and flushed from the CPU
 * cache so the GPU can read it. NULL if it's missing or doesn't fit (the
 * arena is unchanged then). */
void *gamedata_load(const char *name, Arena *arena, size_t *size_out);

/* Reads a text file into memory from the heap, NUL-terminated. For lists
 * read once at start-up; free() it when done. NULL if it's missing. */
char *gamedata_load_text(const char *name, size_t *size_out);

#endif

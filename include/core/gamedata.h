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

#include <gctypes.h>

#include "core/arena.h"

/* Opens the pack if there is one. Call after storage_init(). */
void gamedata_init(void);
void gamedata_shutdown(void);

bool gamedata_from_pack(void);

/* Reads a file into the arena, 32-byte aligned and flushed from the CPU
 * cache so the GPU can read it. NULL if it's missing or doesn't fit (the
 * arena is unchanged then). */
void *gamedata_load(const char *name, Arena *arena, size_t *size_out);

/* Reads size bytes of a file, from offset on, into dst, for a big one that's
 * read a piece at a time. False, with a line in the log, if it's missing or
 * hasn't that many. */
bool gamedata_read(const char *name, u32 offset, void *dst, u32 size);

/* A whole file in a block of MEM2 of its own, kept for the run and named so
 * in the memory report. NULL if it's missing or there's no room. */
void *gamedata_load_kept(const char *name, const char *what, size_t *size_out);

/* A file's size in bytes; 0 if it's missing. */
u32 gamedata_size(const char *name);

/* Where a file is in the pack, to read many files in pack order: FatFs
 * seeks forward from where it is, but backward from the start of the pack,
 * following the chain of clusters, so reading out of order is slow. 0 for
 * loose files or a file the pack doesn't have. */
u32 gamedata_position(const char *name);

/* What gamedata_load() has read on the calling thread since its last
 * call: for load times. */
typedef struct GamedataStats {
    u32 reads;
    u32 bytes;
    u32 microseconds; /* waiting for reads */
} GamedataStats;

GamedataStats gamedata_take_stats(void);

/* Reads a text file into memory from the heap, NUL-terminated. For lists
 * read once at start-up; free() it when done. NULL if it's missing. */
char *gamedata_load_text(const char *name, size_t *size_out);

#endif

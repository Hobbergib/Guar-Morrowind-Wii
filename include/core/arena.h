/*
 * arena.h - linear ("bump") allocator.
 *
 * Streamed content (cells, UI screens, per-frame scratch) is allocated from
 * arenas and released all at once with arena_reset(). Nothing streamed ever
 * touches the general heap, so long play sessions can't fragment memory.
 */
#ifndef GUAR_CORE_ARENA_H
#define GUAR_CORE_ARENA_H

#include <stddef.h>
#include <gctypes.h>

typedef struct Arena {
    const char *name; /* for debug output */
    u8 *base;
    size_t size;
    size_t used;
    size_t high_water; /* largest 'used' ever seen; use it to tune budgets */
} Arena;

/* Wrap an existing block of memory. 'mem' should be 32-byte aligned. If it's
 * NULL (a failed allocation), the arena is empty and every arena_alloc()
 * returns NULL. */
void arena_init(Arena *a, const char *name, void *mem, size_t size);

/* Returns NULL when the arena is full. 'align' must be a power of two;
 * use 32 for anything the GPU reads (textures, display lists). */
void *arena_alloc(Arena *a, size_t size, size_t align);

/* Save and restore a position, for temporary allocations. */
size_t arena_mark(const Arena *a);
void arena_rewind(Arena *a, size_t mark);

/* Release everything at once. */
void arena_reset(Arena *a);

size_t arena_remaining(const Arena *a);

#endif

#include <stdint.h>

#include "core/arena.h"

void arena_init(Arena *a, const char *name, void *mem, size_t size)
{
    a->name = name;
    a->base = (u8 *)mem;
    a->size = mem ? size : 0; /* no memory: every allocation fails cleanly */
    a->used = 0;
    a->high_water = 0;
}

void *arena_alloc(Arena *a, size_t size, size_t align)
{
    if (align == 0)
        align = 4;

    uintptr_t current = (uintptr_t)(a->base + a->used);
    uintptr_t aligned = (current + (align - 1)) & ~(uintptr_t)(align - 1);
    size_t padding = (size_t)(aligned - current);

    if (padding + size > a->size - a->used)
        return NULL;

    a->used += padding + size;
    if (a->used > a->high_water)
        a->high_water = a->used;

    return (void *)aligned;
}

size_t arena_mark(const Arena *a)
{
    return a->used;
}

void arena_rewind(Arena *a, size_t mark)
{
    if (mark <= a->used)
        a->used = mark;
}

void arena_reset(Arena *a)
{
    a->used = 0;
}

size_t arena_remaining(const Arena *a)
{
    return a->size - a->used;
}

/*
 * mem2.h - fixed blocks of MEM2, taken once at start-up.
 *
 * Big arenas (the cell's, music's buffer) come straight from MEM2's free
 * space, below where malloc grows into MEM2 when MEM1 runs out, so each is
 * one block for the whole run and nothing fragments. Call only during
 * start-up, before anything else might use MEM2's free space.
 */
#ifndef GUAR_CORE_MEM2_H
#define GUAR_CORE_MEM2_H

#include <gctypes.h>

/* A 32-byte-aligned block of size bytes, or NULL (logged) if MEM2 is full. */
void *mem2_take(u32 size, const char *what);

#endif

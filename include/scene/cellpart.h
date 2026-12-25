/*
 * cellpart.h - what a cell's file says about one of its creatures or NPCs,
 * written out as a cell file of its own (.gcl, scene/gcl.h): its model,
 * where it was placed, its ID, its script, its body and its AI packages. So
 * one that leaves its cell can be brought to life where it is with
 * cell_open(), without the file it's from (scene/strays.h).
 *
 * Memory: none of its own; the caller keeps the file.
 */
#ifndef GUAR_SCENE_CELLPART_H
#define GUAR_SCENE_CELLPART_H

#include "scene/cell.h"

/* Writes actor i of the cell to out, 32-byte aligned: how many bytes, or 0
 * if room isn't enough. */
u32 cellpart_write(const Cell *cell, u32 i, void *out, u32 room);

/* Whether the place it's opened in is an interior (cell_is_interior). */
void cellpart_set_interior(void *file, bool interior);

#endif

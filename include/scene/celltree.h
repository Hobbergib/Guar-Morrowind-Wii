/*
 * celltree.h - finding a cell's solid objects near a body or along a line
 * without looking at every one: down the tree of their boxes that the
 * converter put in its file (tools/converter/solids.py; physics/boxtree.h).
 * A step the player or an actor takes asks this of each of nine cells, some
 * 2,500 objects, for the ten or so round it.
 *
 * The boxes are where the cell file placed things. Those the world state has
 * moved since (a door that swung, what a script moves) are kept in a list of
 * the cell's own and looked at each time.
 *
 * Main loop only. Memory: the tree is in the cell's file; what's found, 1024
 * objects at a time, .bss (4 KB).
 */
#ifndef GUAR_SCENE_CELLTREE_H
#define GUAR_SCENE_CELLTREE_H

#include <gccore.h>

#include "physics/boxtree.h"
#include "scene/cell.h"

/* Reads the tree out of the cell's loaded file. False if it's damaged. */
bool celltree_open(Cell *cell);

/* Placed object ref isn't where the cell file has it any more (or its turn
 * or size aren't). After cell_moved_refs. */
void celltree_moved(Cell *cell, u32 ref);

/* The solid objects whose boxes meet lo..hi (in the world), and those that
 * have moved, in the cell's order: whether each is really there, and not
 * hidden, is the caller's to check. The list is good until the next call. */
int celltree_near(const Cell *cell, const f32 lo[3], const f32 hi[3], const CellSolid **out);

/* The same along the line from from along dir (a unit vector), up to max
 * units, a few at a time and roughly the nearest first:
 *
 *   CellLine line;
 *   celltree_line(&line, cell, from, dir, max);
 *   for (const CellSolid *s; (s = celltree_next(&line, &max));)
 *
 * Lower max as things are met, and what's farther is left out from then on.
 * One that has moved may come twice. */
typedef struct CellLine {
    const Cell *cell;
    const CellSolid *at;
    int left;
    LineWalk walk;
} CellLine;

void celltree_line(CellLine *line, const Cell *cell, const f32 from[3], const f32 dir[3], f32 max);
const CellSolid *celltree_next(CellLine *line, const f32 *max);

#endif

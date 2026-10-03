/*
 * cellview.h - a page for flying through one cell (Phase 3).
 *
 * Shows a cell from the pack (guarconv pack build) with a free-fly camera:
 *   stick, or the D-pad                         move (forward, back, sideways)
 *   C-stick, right stick, or pointing at edges   look around
 *   R / L (GameCube), 2 / 1 (Wii Remote)         up / down
 *   hold A                                       move faster
 * Console commands: coc "<cell name>" goes to an interior (the first whose
 * name contains the text if none matches exactly), coe <x> <y> to an
 * exterior cell (objects only: no terrain yet), and cells <text> lists
 * interiors. It starts in the Census and Excise Office in Seyda Neen.
 *
 * Memory: the cell, its models, and their textures live in the cell arena
 * (16 MB of MEM2, taken once at start-up), which is reset whenever another
 * cell is loaded, at the start of a frame, when the GPU is idle.
 */
#ifndef GUAR_SCENE_CELLVIEW_H
#define GUAR_SCENE_CELLVIEW_H

#include <gctypes.h>

#include "core/arena.h"

/* Call after gamedata_init(). */
void cellview_init(void);

/* True when the pack has cells. */
bool cellview_has_cells(void);

const Arena *cellview_arena(void);

/* Handles input and loads the wanted cell; call once per frame while the
 * page is shown, before drawing. */
void cellview_update(void);

/* Draws the cell; call before draw2d_begin(). */
void cellview_draw_3d(void);

/* Draws the cell's name, statistics, and the controls. */
void cellview_draw_2d(f32 x, f32 y);

/* Checks that the loaded cell's data hasn't changed in memory since it
 * loaded, and says so in the console and the log (memcheck command). */
void cellview_memcheck(void);

#endif

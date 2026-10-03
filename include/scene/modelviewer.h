/*
 * modelviewer.h - a page for looking at converted models.
 *
 * Lists the models in the pack (guarconv pack build), or in data/models.txt
 * for loose files (guarconv mesh convert), and shows one at a time, lit,
 * with an orbiting camera:
 *   stick (or pointing at the screen edges)  turn around the model
 *   D-pad up / down                          closer / farther
 *   D-pad left / right                       previous / next model (hold to
 *                                            keep going)
 * The console command "view" lists models near the current one; "view <n>"
 * shows one, and "view <text>" the next one whose name contains the text.
 * "grid <n>" draws the model n x n times, to measure what a draw call costs.
 *
 * Memory: the model and its textures live in the viewer's arena (8 MB,
 * taken once from the heap at start-up), which is reset whenever another
 * model is shown, at the start of a frame, when the GPU is idle. The model
 * list is read into the heap once at start-up (about 250 KB for the whole
 * game) and kept.
 */
#ifndef GUAR_SCENE_MODELVIEWER_H
#define GUAR_SCENE_MODELVIEWER_H

#include <gctypes.h>

#include "core/arena.h"

/* Reads the model list and shows the first model. Call after storage_init(). */
void modelviewer_init(void);

/* True when the pack or data/models.txt listed at least one model. */
bool modelviewer_has_models(void);

const Arena *modelviewer_arena(void);

/* Handles input; call once per frame while the page is shown, before
 * drawing. */
void modelviewer_update(void);

/* Draws the model; call before draw2d_begin(). */
void modelviewer_draw_3d(void);

/* Draws the model's name, statistics, and the controls. */
void modelviewer_draw_2d(f32 x, f32 y);

/* Checks that the model's data hasn't changed in memory since it loaded,
 * and says so in the console and the log (memcheck command). */
void modelviewer_memcheck(void);

#endif

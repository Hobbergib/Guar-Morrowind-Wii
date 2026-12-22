/*
 * groundray.h - what OpenMW's thin line straight down meets when it places
 * an actor (MovementSolver::traceDown, physics/mover.h): every shown cell's
 * objects there, and its land split as Bullet's rays split it (the other
 * way from the box's: physics/landgrid.h).
 *
 * Memory: none of its own; callers pass their buffer (static, in the BSS).
 */
#ifndef GUAR_SCENE_GROUNDRAY_H
#define GUAR_SCENE_GROUNDRAY_H

#include <gccore.h>

#include "physics/sweep.h"

/* The triangles a line straight down through (x, y), from top to bottom
 * (world units), can meet, relative to origin: at most max into out
 * (any more are left out); returns how many. */
int groundray_collect(f32 x, f32 y, f32 top, f32 bottom, const f32 origin[3], PhysTri *out,
                      int max);

#endif

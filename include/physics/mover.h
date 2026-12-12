/*
 * mover.h - the player walking, as OpenMW moves actors: a port of its
 * MovementSolver::move and Stepper::step (apps/openmw/mwphysics) on the box
 * trace in physics/sweep.h, with its numbers (constants.hpp,
 * components/misc/constants.hpp): steps up to 34 units, slopes up to 46
 * degrees, a ground offset of 1, a collision margin of 0.2, stairs down
 * within 62, gravity 8.96 m/s^2 at 69.99 units a meter, and its fixes for
 * Morrowind's stairs (the 10- and 20-unit step attempts).
 *
 * The body is OpenMW's actor box, axis aligned; its center is half its
 * height above the feet, as OpenMW's ("vanilla-accurate"). Not yet: water,
 * flying, standing on actors, and OpenMW's pushing out of geometry an actor
 * got stuck in.
 *
 * Plain C with no libogc dependency, so it's tested on a PC.
 */
#ifndef GUAR_PHYSICS_MOVER_H
#define GUAR_PHYSICS_MOVER_H

#include <stdbool.h>

#include "physics/sweep.h"

#define MOVER_STEP_UP   34.0f
#define MOVER_STEP_DOWN 62.0f
#define MOVER_MAX_SLOPE 46.0f               /* degrees */
#define MOVER_GRAVITY   (8.96f * 69.99125f) /* units a second squared */
#define MOVER_MAX_FALL  (-4005.5f)          /* units a second (Constants::MaxFallSpeed) */

typedef struct Mover {
    V3 feet;    /* relative to the triangles' origin */
    V3 half;    /* the box's half sizes */
    V3 inertia; /* OpenMW's: what falling (and sliding down slopes) carries */
    bool on_ground;
    bool on_slope; /* on ground too steep to stand on: sliding */
} Mover;

/* A box of half sizes half with its feet at feet, falling until it lands. */
void mover_init(Mover *m, V3 feet, V3 half);

/* One step of dt seconds, moving at movement units a second (OpenMW's
 * actor movement: z above 0 jumps, from the ground), against the triangles
 * near the body (relative to the same origin as feet). In the air the
 * movement adds to what the fall (or the jump) carries. */
void mover_move(Mover *m, V3 movement, float dt, const PhysTri *tris, int count);

/* mover_move walking at (vx, vy), without jumping. */
void mover_step(Mover *m, float vx, float vy, float dt, const PhysTri *tris, int count);

/* Puts the body straight down onto what's below, within max_height, as
 * OpenMW places actors (MovementSolver::traceDown): 1 above it, standing.
 * False, and left where it is, if there's nothing. */
bool mover_trace_down(Mover *m, float max_height, const PhysTri *tris, int count);

/* Whether a surface with this (unit, world) normal can be stood on. */
bool mover_walkable(V3 normal);

#endif

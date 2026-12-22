/*
 * mover.h - the player walking, as OpenMW moves actors: a port of its
 * MovementSolver::move and Stepper::step (apps/openmw/mwphysics) on the box
 * trace in physics/sweep.h, with its numbers (constants.hpp,
 * components/misc/constants.hpp): steps up to 34 units, slopes up to 46
 * degrees, a ground offset of 1, a collision margin of 0.2, stairs down
 * within 62, gravity 9.8 yards a second squared (Constants::GravityUnits),
 * and its fixes for Morrowind's stairs (the 10- and 20-unit step attempts);
 * before each step, OpenMW's pushing out of what the box got stuck in
 * (MovementSolver::unstuck).
 *
 * The body is OpenMW's actor box, axis aligned; its center is half its
 * height above the feet, as OpenMW's ("vanilla-accurate"). Other actors'
 * boxes stop it as OpenMW's do: it doesn't step up onto them (nor down),
 * pushing out of things leaves them out, and one stood on holds it up
 * without counting as ground ("vanilla allows actors to float on top of
 * other actors"), so it falls off when it moves. Not yet: water and flying.
 *
 * tools/physref runs OpenMW's own MovementSolver (on Bullet) beside this
 * one on the same shapes and compares them step by step.
 *
 * Plain C with no libogc dependency, so it's tested on a PC.
 */
#ifndef GUAR_PHYSICS_MOVER_H
#define GUAR_PHYSICS_MOVER_H

#include <stdbool.h>

#include "physics/actorsweep.h"
#include "physics/sweep.h"

#define MOVER_STEP_UP   34.0f
#define MOVER_STEP_DOWN 62.0f
#define MOVER_MAX_SLOPE 46.0f          /* degrees */
#define MOVER_GRAVITY   (9.8f * 64.0f) /* units a second squared (Constants::GravityUnits) */
#define MOVER_MAX_FALL  (-4005.5f)     /* units a second (Constants::MaxFallSpeed) */

typedef struct Mover {
    V3 feet;    /* relative to the triangles' origin */
    V3 half;    /* the box's half sizes */
    V3 inertia; /* OpenMW's: what falling (and sliding down slopes) carries */
    bool on_ground;
    bool on_slope;         /* on ground too steep to stand on: sliding */
    unsigned stuck_frames; /* steps in a row it was pushed out of something */
    V3 last_stuck;         /* where that began (relative to the same origin as feet) */
} Mover;

/* A box of half sizes half with its feet at feet, falling until it lands. */
void mover_init(Mover *m, V3 feet, V3 half);

/* One step of dt seconds, moving at movement units a second (OpenMW's
 * actor movement: z above 0 jumps, from the ground), against the triangles
 * near the body (relative to the same origin as feet). In the air the
 * movement adds to what the fall (or the jump) carries. */
void mover_move(Mover *m, V3 movement, float dt, const PhysTri *tris, int count);

/* What a body moves among: triangles, and other actors' boxes, relative
 * to the same origin as its feet. */
typedef struct PhysWorld {
    const PhysTri *tris;
    int count;
    const PhysBox *actors;
    int actor_count;
} PhysWorld;

/* mover_move among other actors too. */
void mover_move_among(Mover *m, V3 movement, float dt, const PhysWorld *world);

/* OpenMW's MovementSolver::unstuck, before each mover_move with the same
 * movement: if the box overlaps something, it's pushed out (by what the
 * overlaps add up to, else straight up by as much, else by 10), unless it
 * isn't trying to move or has been stuck in the same place for 10 steps.
 * While stuck, mover_move counts it as standing on level ground. Other
 * actors are left out, as OpenMW's contact test leaves them out. */
void mover_unstuck(Mover *m, V3 movement, const PhysTri *tris, int count);

/* mover_move walking at (vx, vy), without jumping. */
void mover_step(Mover *m, float vx, float vy, float dt, const PhysTri *tris, int count);

/* Puts the body straight down onto what's below, within max_height, as
 * OpenMW places actors (MovementSolver::traceDown): 1 above it, standing.
 * Where the box lands on something too steep, or more than 35 from where a
 * thin line straight down from the feet meets something, the feet go where
 * the line does (some of Morrowind.esm's door destinations need it). False,
 * and left where it is, if there's nothing.
 * The box meets tris; the line meets ray_tris: the same things, but with
 * the land split as Bullet's rays split it, the other way from its box
 * sweeps (terrain_collect_ray, physics/landgrid.h). Only what's straight
 * below the feet matters to the line. With no land, pass tris twice. */
bool mover_trace_down(Mover *m, float max_height, const PhysTri *tris, int count,
                      const PhysTri *ray_tris, int ray_count);

/* MovementSolver::traceDown for any actor's box: a box of half sizes half,
 * its center offset from the actor's position, traced straight down from
 * position within max_height, then the thin line from the position itself
 * (as above). True with *out where the actor's position lands (1 above
 * what it stands on) and *on_slope; false if there's nothing below. The
 * triangles are relative to the same origin as position. */
bool mover_trace_down_box(V3 half, V3 offset, V3 position, float max_height, const PhysTri *tris,
                          int count, const PhysTri *ray_tris, int ray_count, V3 *out,
                          bool *on_slope);

/* Whether a surface with this (unit, world) normal can be stood on. */
bool mover_walkable(V3 normal);

#endif

/*
 * mover.h - a body moving, as OpenMW moves actors: a port of its
 * MovementSolver::move and Stepper::step (apps/openmw/mwphysics) on the box
 * trace in physics/sweep.h (Bullet's own code, as OpenMW's), rounding where
 * they round: positions are floats in the world, with its numbers (constants.hpp,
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
 * other actors"), so it falls off when it moves.
 *
 * With its feet under the swim level a body swims, and one that flies does
 * so anywhere: it goes where it's steered, up and down too, and nothing
 * pulls it down. Swimming, it doesn't get out into the air (but walks out
 * where the bottom rises); one that only swims doesn't step up out of the
 * water either. Not yet: the dead and paralysed floating up, walking on
 * water, slow falling, and storms.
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
#define MOVER_DRY       (-3.0e38f)     /* no water: its height, and the swim level */

typedef struct Mover {
    V3 feet;    /* in the world */
    V3 half;    /* the box's half sizes */
    V3 inertia; /* OpenMW's: what falling (and sliding down slopes) carries */
    bool on_ground;
    bool on_slope;         /* on ground too steep to stand on: sliding */
    unsigned stuck_frames; /* steps in a row it was pushed out of something */
    V3 last_stuck;         /* where that began */
    /* Water and wings (mover_water, mover_init: neither). */
    float water;      /* how high the water is */
    float swim_level; /* with its feet under this it swims */
    bool flies;       /* and nothing pulls it down */
    bool only_swims;  /* isPureWaterCreature */
} Mover;

/* A box of half sizes half with its feet at feet, falling until it lands;
 * on dry land. */
void mover_init(Mover *m, V3 feet, V3 half);

/* The water round it, at height water (MOVER_DRY: none): it swims once
 * swim_height (fSwimHeightScale) of its height is under, a height that's
 * twice half_height: its drawn box's, with an NPC's race (OpenMW's
 * getRenderingHalfExtents). */
void mover_water(Mover *m, float water, float half_height, float swim_height);
bool mover_swims(const Mover *m);

/* A movement to the side, forward and up, as a body that faces yaw and
 * looks down by pitch (radians) makes it in the world. */
V3 mover_steer(V3 movement, float yaw, float pitch);

/* What a body moves among: triangles, and other actors' boxes relative to
 * the triangles' origin (near the body, so that they keep their precision;
 * the body's own position is the world's). */
typedef struct PhysWorld {
    PhysTris tris;
    const PhysBox *actors;
    int actor_count;
} PhysWorld;

/* One step of dt seconds, moving at movement units a second (OpenMW's
 * actor movement, turned by the body's yaw: z above 0 jumps, from the
 * ground). In the air the movement adds to what the fall (or the jump)
 * carries. steered: the same, turned by its pitch too, which is how it goes
 * where it swims or flies (mover_steer; looking straight ahead, movement
 * again). */
void mover_move(Mover *m, V3 movement, V3 steered, float dt, const PhysWorld *world);

/* OpenMW's MovementSolver::unstuck, before each mover_move with the same
 * steered movement: if the box overlaps something, it's pushed out (by what
 * the overlaps add up to, else straight up by as much, else by 10), unless
 * it isn't trying to move or has been stuck in the same place for 10 steps.
 * While stuck, mover_move counts it as standing on level ground. Other
 * actors are left out, as OpenMW's contact test leaves them out. */
void mover_unstuck(Mover *m, V3 steered, const PhysWorld *world);

/* Puts the body straight down onto what's below, within max_height, as
 * OpenMW places actors (MovementSolver::traceDown): 1 above it, standing.
 * Where the box lands on something too steep, or more than 35 from where a
 * thin line straight down from the feet meets something, the feet go where
 * the line does (some of Morrowind.esm's door destinations need it). False,
 * and left where it is, if there's nothing.
 * The box meets world's triangles; the line meets ray_tris (relative to the
 * same origin): the same things, but with the land split as Bullet's rays
 * split it, the other way from its box sweeps (terrain_collect_ray,
 * physics/landgrid.h). Only what's straight below the feet matters to the
 * line. With no land, pass the world's triangles again. */
bool mover_trace_down(Mover *m, float max_height, const PhysWorld *world, const PhysTri *ray_tris,
                      int ray_count);

/* MovementSolver::traceDown for any actor's box: a box of half sizes half,
 * its center offset from the actor's position, traced straight down from
 * position within max_height, then the thin line from the position itself
 * (as above). True with *out where the actor's position lands (1 above
 * what it stands on) and *on_slope; false if there's nothing below. */
bool mover_trace_down_box(V3 half, V3 offset, V3 position, float max_height, const PhysWorld *world,
                          const PhysTri *ray_tris, int ray_count, V3 *out, bool *on_slope);

/* Whether a surface with this (unit, world) normal can be stood on. */
bool mover_walkable(V3 normal);

#endif

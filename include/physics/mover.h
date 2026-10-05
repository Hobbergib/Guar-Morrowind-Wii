/*
 * mover.h - the player walking: gravity, sliding along walls, up and down
 * stairs, and standing only on slopes gentle enough, with OpenMW's numbers
 * (apps/openmw/mwphysics, components/misc/constants.hpp): steps up to 34
 * units, slopes up to 46 degrees, gravity 627 units a second squared (8.96
 * m/s^2 at 70 units a meter), and walking down stairs and slopes that drop
 * up to 62 units without falling.
 *
 * Two shapes, both swept through triangles (physics/sweep.h):
 *
 * - The body: an ellipsoid 58 units wide (OpenMW's player box is about 58 x
 *   57 x 133) floating a step's height above the feet, up to 133 units. It
 *   slides along walls; anything lower than a step passes under it, and
 *   anything too steep to stand on counts as a vertical wall, so walking
 *   can't ride up it.
 * - The ground probe: a 12-unit ball under the body's middle, cast down to
 *   find where the feet stand. A step the body floats over lifts the feet
 *   as the probe reaches it; going down, the feet follow the ground. On an
 *   edge the feet stay up while the probe touches it. Falling, the probe
 *   slides down what's too steep to stand on.
 *
 * Plain C with no libogc dependency, so it's tested on a PC.
 */
#ifndef GUAR_PHYSICS_MOVER_H
#define GUAR_PHYSICS_MOVER_H

#include <stdbool.h>

#include "physics/sweep.h"

#define MOVER_STEP_UP   34.0f
#define MOVER_STEP_DOWN 62.0f
#define MOVER_MAX_SLOPE 46.0f   /* degrees */
#define MOVER_GRAVITY   627.2f  /* units a second squared */
#define MOVER_MAX_FALL  6000.0f /* units a second */

typedef struct Mover {
    V3 feet;    /* relative to the triangles' origin */
    float fall; /* vertical speed, units a second (up is positive) */
    bool on_ground;
    SweepBody body; /* the floating ellipsoid's radii */
} Mover;

/* A body of OpenMW's player's size with its feet at feet, falling until it
 * lands. */
void mover_init(Mover *m, V3 feet);

/* One step of dt seconds, walking at (vx, vy) units a second, against the
 * triangles near the body (relative to the same origin as feet). */
void mover_step(Mover *m, float vx, float vy, float dt, const PhysTri *tris, int count);

/* Whether a surface with this (unit, world) normal can be stood on. */
bool mover_walkable(V3 normal);

#endif

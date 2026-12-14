/*
 * actorsweep.h - a moving box against other actors' boxes, as OpenMW's
 * movement traces meet them (Bullet's sweep of the actor's box against
 * theirs, then ActorConvexCallback's rule for actors, apps/openmw/mwphysics/
 * actorconvexcallback.cpp).
 *
 * Actors' boxes are axis aligned, as OpenMW's are by default (a box that
 * isn't square and centered is the one round its turned box: docs/status.md).
 * A box that overlaps another actor's where it stands collides with it "as
 * though they are both cylinders": only while moving towards the other's
 * middle, along the ground, at once, pushed straight away from it. So
 * actors that overlap can walk apart, as in vanilla Morrowind.
 *
 * Plain C with no libogc dependency, so it's tested on a PC.
 */
#ifndef GUAR_PHYSICS_ACTORSWEEP_H
#define GUAR_PHYSICS_ACTORSWEEP_H

#include "physics/sweep.h"

/* Another actor's collision box, relative to the same origin as the trace. */
typedef struct PhysBox {
    V3 center;
    V3 half;
} PhysBox;

/* After sweep_box's trace (*out) of a box (half sizes half) from center
 * start toward end: if one of the boxes is met before what the trace met,
 * that's what it met instead (out->actor). me is where the moving box's
 * center stands now: OpenMW tests the overlap there, where its collision
 * object is, wherever the trace starts. */
void sweep_actors(V3 half, V3 me, V3 start, V3 end, const PhysBox *boxes, int count, Trace *out);

#endif

/*
 * ray.h - what a line from the origin meets: a triangle or a sphere. For
 * what the player faces, what an actor sees in its way, and the thin line
 * that OpenMW's traceDown checks a landing with.
 *
 * Plain C with no libogc dependency, so it's tested on a PC.
 */
#ifndef GUAR_PHYSICS_RAY_H
#define GUAR_PHYSICS_RAY_H

#include <stdbool.h>

#include "physics/sweep.h" /* V3, PhysTri */

/* Whether the line from the origin along dir crosses triangle t (from
 * either side), and how far along it, in lengths of dir (Moller and
 * Trumbore's test). For what the player faces. */
bool ray_hits_triangle(V3 dir, const PhysTri *t, float *distance);

/* Whether the line from the origin along dir (a unit vector) meets the
 * sphere at center, and where it goes in (*distance). From inside the
 * sphere it counts only when it points within half the radius of the
 * middle, at distance 0, so a sphere round the eye isn't met whichever way
 * it looks. */
bool ray_hits_sphere(V3 dir, V3 center, float radius, float *distance);

/* Whether the line from the origin along dir meets the box at center, half
 * its size each way, and where it goes in (0 from inside it). */
bool ray_hits_box(V3 dir, V3 center, V3 half, float *distance);

#endif

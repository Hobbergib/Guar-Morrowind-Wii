/*
 * bulletcast.h - one box against one triangle, as Bullet decides it: the
 * sweep OpenMW moves actors with (btContinuousConvexCollision, as
 * btCollisionWorld runs it on each triangle of a mesh or a heightfield), and
 * the contact test its unstuck uses (btConvexConcaveCollisionAlgorithm).
 * Bullet's own files do it (third_party/bullet), in double precision as
 * OpenMW builds Bullet, because how it rounds decides steps and slopes.
 *
 * Bullet stops a sweep 0.001 short of touching, may find the touch at any
 * point of the two that meet (a box's high corner on a wall), and rounds its
 * own way where a box meets two triangles at once.
 *
 * Several times the work of an exact test, so physics/sweep.c asks only
 * about triangles its own test says could matter.
 *
 * Positions in the world, not relative to somewhere near: OpenMW's rounding
 * is the world's. Memory: 128 answers it remembers (bullet_cast_touching),
 * .bss (27 KB); EPA (boxes already in deep) takes about 40 KB of the stack.
 *
 * The callable part is C, with no libogc dependency, so it's tested on a PC.
 */
#ifndef GUAR_PHYSICS_BULLETCAST_H
#define GUAR_PHYSICS_BULLETCAST_H

#include <stdbool.h>

#include "physics/sweep.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct BulletHit {
    double fraction;  /* of the way the box got */
    double normal[3]; /* the triangle's, toward the box */
    double point[3];  /* where on the triangle */
} BulletHit;

/* Sweeps a box (half sizes half) from center from to center to; false if it
 * doesn't meet the triangle, or starts leaving it. The triangle's corners
 * are from its shape's middle, center (physics/sweep.h's PhysShape). */
bool bullet_cast(V3 half, const double from[3], const double to[3], const double center[3],
                 const double tri[3][3], BulletHit *out);

/* The same answer, for a box that touches the triangle where it starts, or
 * nearly. A body in a tight corner, or put down half inside a slope, sweeps
 * many ways from each place it tries, in one step. How deep it is there, and
 * the way out, are most of the work (EPA's: some 40 us on the Wii), and the
 * same whichever way it goes: asked once, and remembered. */
bool bullet_cast_touching(V3 half, const double from[3], const double to[3], const double center[3],
                          const double tri[3][3], BulletHit *out);

/* Whether the box at at touches the triangle, as Bullet's contact test
 * sees it: also when it's a little way off (a fiftieth of the box's size, if
 * the box round the triangle still overlaps it). How far apart they are
 * (negative: how deep), and the way out. */
bool bullet_touch(V3 half, const double at[3], const double center[3], const double tri[3][3],
                  double *distance, double normal[3]);

#ifdef __cplusplus
}
#endif

#endif

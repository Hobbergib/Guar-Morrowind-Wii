/*
 * nearby.h - the collision triangles near something: every shown cell's land
 * and objects in a box, as a body moves among them (physics/sweep.h).
 *
 * Memory: none of its own; callers pass their buffers (static, in the BSS).
 */
#ifndef GUAR_SCENE_NEARBY_H
#define GUAR_SCENE_NEARBY_H

#include <gccore.h>

#include "physics/sweep.h"

#define NEARBY_SHAPES 32 /* the land and the objects of each cell a body can reach */

/* The triangles in lo..hi (in the world), relative to origin: at most max
 * into list, their shapes into shapes. out is what the sweeps take; when
 * out->count is max, some may be left out. */
void nearby_triangles(const f32 lo[3], const f32 hi[3], V3 origin, PhysTri *list, int max,
                      PhysShape shapes[NEARBY_SHAPES], PhysTris *out);

#endif

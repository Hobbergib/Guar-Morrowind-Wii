/*
 * nearby.h - the collision triangles near something: every shown cell's land
 * and objects in a box, as a body moves among them (physics/sweep.h).
 *
 * Memory: callers pass their buffers (static, in the BSS); one is here for
 * those that use theirs at once (NEARBY_BUFFER triangles, 72 KB).
 */
#ifndef GUAR_SCENE_NEARBY_H
#define GUAR_SCENE_NEARBY_H

#include <gccore.h>

#include "physics/sweep.h"

#define NEARBY_SHAPES 32 /* the land and the objects of each cell a body can reach */

/* A buffer to gather into, for what's worked out before anything else can
 * use it: putting actors on the ground and walking them, one at a time. */
#define NEARBY_BUFFER 2048
PhysTri *nearby_buffer(void);

/* The triangles in lo..hi (in the world), relative to origin: at most max
 * into list, their shapes into shapes. out is what the sweeps take; when
 * out->count is max, some may be left out. */
void nearby_triangles(const f32 lo[3], const f32 hi[3], V3 origin, PhysTri *list, int max,
                      PhysShape shapes[NEARBY_SHAPES], PhysTris *out);

#endif

/*
 * coltree.h - a model's collision triangles (tools/converter/collision.py:
 * its .gmd's collision section, docs/formats.md) and finding those of one
 * placed copy inside a box or along a line: the box or the line goes into
 * the model's 16-bit steps and down its tree of boxes (physics/boxtree.h),
 * and each triangle found is placed as the object is. For a box, it's kept
 * only if its bounds overlap the box.
 *
 * Plain C with no libogc dependency, so it's tested on a PC.
 */
#ifndef GUAR_PHYSICS_COLTREE_H
#define GUAR_PHYSICS_COLTREE_H

#include <stdint.h>

#include "physics/boxtree.h"
#include "physics/sweep.h"

/* A model's collision: vertex v is at center + scale x vertices[v], in the
 * model's own space. */
typedef struct ModelCollision {
    float center[3], scale;
    float sphere_center[3], sphere_radius;
    const int16_t (*vertices)[3];
    const uint16_t (*triangles)[3];
    const BoxNode *nodes; /* of the triangles; node 0 is the root */
    uint32_t vertex_count, triangle_count, node_count;
} ModelCollision;

/* The triangles of the copy placed by matrix (3 rows of 4: rotation x a
 * uniform scale, then translation) whose bounds overlap the box lo..hi
 * (world units), relative to origin: at most max into out; returns how
 * many. */
int coltree_collect(const ModelCollision *mc, const float matrix[3][4], const float lo[3],
                    const float hi[3], const float origin[3], PhysTri *out, int max);

/* How far along the line from from along dir (a unit vector) it meets the
 * copy placed by matrix, from either side, or max if it doesn't before. */
float coltree_ray(const ModelCollision *mc, const float matrix[3][4], const float from[3],
                  const float dir[3], float max);

#endif

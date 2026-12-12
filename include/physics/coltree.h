/*
 * coltree.h - a model's collision triangles (tools/converter/collision.py:
 * its .gmd's collision section, docs/formats.md) and finding those of one
 * placed copy inside a box: the box goes into the model's 16-bit steps and
 * down its tree of boxes, and each triangle found is placed as the object
 * is and kept only if its bounds overlap the box.
 *
 * Plain C with no libogc dependency, so it's tested on a PC.
 */
#ifndef GUAR_PHYSICS_COLTREE_H
#define GUAR_PHYSICS_COLTREE_H

#include <stdint.h>

#include "physics/sweep.h"

/* A node of a model's collision tree: a box in the model's 16-bit position
 * steps; a leaf (count > 0) holds count triangles from first; an inner node's
 * children are the next node and node first. */
typedef struct CollisionNode {
    int16_t min[3], max[3];
    uint16_t first, count;
} CollisionNode;

/* A model's collision: vertex v is at center + scale x vertices[v], in the
 * model's own space. */
typedef struct ModelCollision {
    float center[3], scale;
    float sphere_center[3], sphere_radius;
    const int16_t (*vertices)[3];
    const uint16_t (*triangles)[3];
    const CollisionNode *nodes; /* node 0 is the root */
    uint32_t vertex_count, triangle_count, node_count;
} ModelCollision;

/* The triangles of the copy placed by matrix (3 rows of 4: rotation x a
 * uniform scale, then translation) whose bounds overlap the box lo..hi
 * (world units), relative to origin: at most max into out; returns how
 * many. */
int coltree_collect(const ModelCollision *mc, const float matrix[3][4], const float lo[3],
                    const float hi[3], const float origin[3], PhysTri *out, int max);

#endif

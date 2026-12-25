/*
 * boxtree.h - trees of boxes in 16-bit steps, as the converter makes them:
 * a model's triangles (physics/coltree.h) and a cell's placed objects
 * (scene/celltree.h). Finds what a box or a line meets by going down only
 * where it does.
 *
 *   BoxWalk w;
 *   boxwalk_start(&w, nodes, lo, hi);
 *   for (const BoxNode *leaf; (leaf = boxwalk_next(&w));)
 *       ... things leaf->first to leaf->first + leaf->count - 1
 *
 * Plain C with no libogc dependency, so it's tested on a PC.
 */
#ifndef GUAR_PHYSICS_BOXTREE_H
#define GUAR_PHYSICS_BOXTREE_H

#include <stdbool.h>
#include <stdint.h>

/* A box in the tree's steps; a leaf (count > 0) holds count things from
 * first; an inner node's children are the next node and node first. Node 0
 * is the root. */
typedef struct BoxNode {
    int16_t min[3], max[3];
    uint16_t first, count;
} BoxNode;

#define BOXTREE_DEPTH 64 /* the converter's are less than 20 deep */

/* Whether a tree read from a file holds together: every child and every
 * leaf's things there. */
bool boxtree_valid(const BoxNode *nodes, uint32_t node_count, uint32_t thing_count);

typedef struct BoxWalk {
    const BoxNode *nodes;
    int lo[3], hi[3];
    int top;
    uint16_t stack[BOXTREE_DEPTH];
} BoxWalk;

/* The leaves whose boxes meet lo..hi (in the tree's steps, and a step more
 * each way), in the tree's order. */
void boxwalk_start(BoxWalk *walk, const BoxNode *nodes, const float lo[3], const float hi[3]);
const BoxNode *boxwalk_next(BoxWalk *walk); /* NULL: no more */

typedef struct LineWalk {
    const BoxNode *nodes;
    float from[3];
    float by[3];  /* 1 / its way along each axis */
    float margin; /* how much bigger the boxes count */
    float max;    /* how far it goes: lower it as things are met, and what's
                   * farther is left out from then on */
    int top;
    struct {
        float enter;
        uint16_t node;
    } stack[BOXTREE_DEPTH];
} LineWalk;

/* The leaves whose boxes, margin bigger all round, the line from from along
 * dir meets within max (in lengths of dir; the rest is in the tree's steps):
 * roughly the nearest first. */
void linewalk_start(LineWalk *walk, const BoxNode *nodes, const float from[3], const float dir[3],
                    float margin, float max);
const BoxNode *linewalk_next(LineWalk *walk);

#endif

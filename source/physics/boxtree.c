#include <math.h>
#include <stddef.h>

#include "core/fpu.h"
#include "physics/boxtree.h"

#define FARTHEST 1e6f /* steps: past any tree's */

bool boxtree_valid(const BoxNode *nodes, uint32_t node_count, uint32_t thing_count)
{
    for (uint32_t i = 0; i < node_count; i++) {
        const BoxNode *n = &nodes[i];
        if (n->count ? n->first + (uint32_t)n->count > thing_count
                     : n->first <= i || n->first >= node_count || i + 1 >= node_count)
            return false;
    }
    return node_count > 0;
}

/* A whole step, x or the next below or above it. */
static int step_of(float x, int beyond)
{
    return (int)fpu_max(-FARTHEST, fpu_min(x, FARTHEST)) + beyond;
}

void boxwalk_start(BoxWalk *w, const BoxNode *nodes, const float lo[3], const float hi[3])
{
    w->nodes = nodes;
    for (int k = 0; k < 3; k++) {
        /* A step for the fraction cut off, and one for rounding. */
        w->lo[k] = step_of(lo[k], -2);
        w->hi[k] = step_of(hi[k], 2);
    }
    w->stack[0] = 0;
    w->top = 1;
}

const BoxNode *boxwalk_next(BoxWalk *w)
{
    const int x0 = w->lo[0], y0 = w->lo[1], z0 = w->lo[2];
    const int x1 = w->hi[0], y1 = w->hi[1], z1 = w->hi[2];
    while (w->top > 0) {
        const BoxNode *n = &w->nodes[w->stack[--w->top]];
        while (x1 >= n->min[0] && x0 <= n->max[0] && y1 >= n->min[1] && y0 <= n->max[1] &&
               z1 >= n->min[2] && z0 <= n->max[2]) {
            if (n->count)
                return n;
            if (w->top == BOXTREE_DEPTH)
                break; /* deeper than the converter makes them */
            w->stack[w->top++] = n->first;
            n++;
        }
    }
    return NULL;
}

/* Where the line goes into a node's box, if it does within its length. */
static bool line_enters(const LineWalk *w, const BoxNode *n, float *enter)
{
    float in = 0.0f, out = w->max;
    for (int k = 0; k < 3; k++) {
        float a = ((float)n->min[k] - w->margin - w->from[k]) * w->by[k];
        float b = ((float)n->max[k] + w->margin - w->from[k]) * w->by[k];
        in = fpu_max(in, fpu_min(a, b));
        out = fpu_min(out, fpu_max(a, b));
    }
    *enter = in;
    return in <= out;
}

void linewalk_start(LineWalk *w, const BoxNode *nodes, const float from[3], const float dir[3],
                    float margin, float max)
{
    w->nodes = nodes;
    w->margin = margin;
    w->max = max;
    for (int k = 0; k < 3; k++) {
        w->from[k] = from[k];
        w->by[k] = fabsf(dir[k]) > 1e-20f ? 1.0f / dir[k] : 1e20f;
    }
    w->top = 0;
    float enter;
    if (line_enters(w, nodes, &enter)) {
        w->stack[0].enter = enter;
        w->stack[0].node = 0;
        w->top = 1;
    }
}

const BoxNode *linewalk_next(LineWalk *w)
{
    while (w->top > 0) {
        w->top--;
        if (w->stack[w->top].enter > w->max)
            continue; /* something nearer was met since */
        const BoxNode *n = &w->nodes[w->stack[w->top].node];
        while (!n->count) {
            const BoxNode *near = n + 1, *far = &w->nodes[n->first];
            float in_near, in_far;
            bool a = line_enters(w, near, &in_near), b = line_enters(w, far, &in_far);
            if (!a && !b)
                break;
            if (!a || (b && in_far < in_near)) {
                const BoxNode *other = near;
                near = far;
                far = other;
                in_far = in_near;
            }
            if (a && b && w->top < BOXTREE_DEPTH) {
                w->stack[w->top].enter = in_far;
                w->stack[w->top].node = (uint16_t)(far - w->nodes);
                w->top++;
            }
            n = near;
        }
        if (n->count)
            return n;
    }
    return NULL;
}

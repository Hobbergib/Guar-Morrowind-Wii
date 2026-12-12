#include <math.h>

#include "physics/coltree.h"

#define TREE_DEPTH 64

int coltree_collect(const ModelCollision *mc, const float m[3][4], const float lo[3],
                    const float hi[3], const float origin[3], PhysTri *out, int max)
{
    float s2 = m[0][0] * m[0][0] + m[1][0] * m[1][0] + m[2][0] * m[2][0];
    if (s2 <= 0.0f || mc->scale <= 0.0f || max <= 0)
        return 0;

    /* The box in the model's steps: the bounds of its eight corners taken
     * back through the placement (a rotation with a uniform scale), and a
     * step more each way for rounding. */
    float qlo[3] = { INFINITY, INFINITY, INFINITY }, qhi[3] = { -INFINITY, -INFINITY, -INFINITY };
    for (int corner = 0; corner < 8; corner++) {
        float d[3];
        for (int k = 0; k < 3; k++)
            d[k] = ((corner >> k) & 1 ? hi[k] : lo[k]) - m[k][3];
        for (int k = 0; k < 3; k++) {
            float local = (m[0][k] * d[0] + m[1][k] * d[1] + m[2][k] * d[2]) / s2;
            float q = (local - mc->center[k]) / mc->scale;
            qlo[k] = fminf(qlo[k], q);
            qhi[k] = fmaxf(qhi[k], q);
        }
    }
    for (int k = 0; k < 3; k++) {
        qlo[k] -= 1.0f;
        qhi[k] += 1.0f;
    }
    float shift[3] = { m[0][3] - origin[0], m[1][3] - origin[1], m[2][3] - origin[2] };
    float blo[3] = { lo[0] - origin[0], lo[1] - origin[1], lo[2] - origin[2] };
    float bhi[3] = { hi[0] - origin[0], hi[1] - origin[1], hi[2] - origin[2] };

    int n = 0;
    uint16_t stack[TREE_DEPTH];
    int top = 0;
    stack[top++] = 0;
    while (top > 0 && n < max) {
        const CollisionNode *node = &mc->nodes[stack[--top]];
        if (qhi[0] < node->min[0] || qlo[0] > node->max[0] || qhi[1] < node->min[1] ||
            qlo[1] > node->max[1] || qhi[2] < node->min[2] || qlo[2] > node->max[2])
            continue;
        if (node->count) {
            for (uint32_t i = node->first; i < node->first + (uint32_t)node->count && n < max;
                 i++) {
                PhysTri *t = &out[n];
                float tlo[3] = { INFINITY, INFINITY, INFINITY };
                float thi[3] = { -INFINITY, -INFINITY, -INFINITY };
                for (int c = 0; c < 3; c++) {
                    const int16_t *v = mc->vertices[mc->triangles[i][c]];
                    float x = mc->center[0] + mc->scale * v[0];
                    float y = mc->center[1] + mc->scale * v[1];
                    float z = mc->center[2] + mc->scale * v[2];
                    float *w = &t->v[c].x;
                    for (int k = 0; k < 3; k++) {
                        w[k] = m[k][0] * x + m[k][1] * y + m[k][2] * z + shift[k];
                        tlo[k] = fminf(tlo[k], w[k]);
                        thi[k] = fmaxf(thi[k], w[k]);
                    }
                }
                if (thi[0] < blo[0] || tlo[0] > bhi[0] || thi[1] < blo[1] || tlo[1] > bhi[1] ||
                    thi[2] < blo[2] || tlo[2] > bhi[2])
                    continue; /* in the tree's box, but not in this one */
                n++;
            }
            continue;
        }
        if (top + 2 > TREE_DEPTH)
            continue;                                    /* deeper than the converter makes them */
        stack[top++] = node->first;                      /* the second child */
        stack[top++] = (uint16_t)(node - mc->nodes + 1); /* the first, next */
    }
    return n;
}

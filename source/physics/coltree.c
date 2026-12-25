#include <math.h>
#include <stdbool.h>

#include "core/fpu.h"
#include "physics/coltree.h"
#include "physics/ray.h"

#define LINE_MARGIN 0.1f /* units: more than a line's place in the model rounds by */

/* Triangle i placed by matrix m, then moved by shift. */
static void place(const ModelCollision *mc, const float m[3][4], const float shift[3], uint32_t i,
                  PhysTri *out)
{
    for (int c = 0; c < 3; c++) {
        const int16_t *v = mc->vertices[mc->triangles[i][c]];
        float x = mc->center[0] + mc->scale * v[0];
        float y = mc->center[1] + mc->scale * v[1];
        float z = mc->center[2] + mc->scale * v[2];
        out->v[c] = (V3){ m[0][0] * x + m[0][1] * y + m[0][2] * z + shift[0],
                          m[1][0] * x + m[1][1] * y + m[1][2] * z + shift[1],
                          m[2][0] * x + m[2][1] * y + m[2][2] * z + shift[2] };
    }
}

static bool overlaps(float a, float b, float c, float lo, float hi)
{
    return fpu_max(a, fpu_max(b, c)) >= lo && fpu_min(a, fpu_min(b, c)) <= hi;
}

/* The square of the placement's scale; 0 if it can't be undone. */
static float scale2(const ModelCollision *mc, const float m[3][4])
{
    return mc->scale > 0.0f ? m[0][0] * m[0][0] + m[1][0] * m[1][0] + m[2][0] * m[2][0] : 0.0f;
}

int coltree_collect(const ModelCollision *mc, const float m[3][4], const float lo[3],
                    const float hi[3], const float origin[3], PhysTri *out, int max)
{
    float s2 = scale2(mc, m);
    if (s2 <= 0.0f || max <= 0)
        return 0;

    /* The box in the model's steps: the bounds of the box taken back through
     * the placement (a rotation with a uniform scale). */
    float by = 1.0f / (s2 * mc->scale), qlo[3], qhi[3], d[3], h[3];
    for (int k = 0; k < 3; k++) {
        d[k] = 0.5f * (lo[k] + hi[k]) - m[k][3];
        h[k] = 0.5f * (hi[k] - lo[k]);
    }
    for (int k = 0; k < 3; k++) {
        float at = (m[0][k] * d[0] + m[1][k] * d[1] + m[2][k] * d[2]) * by;
        float reach = (fabsf(m[0][k]) * h[0] + fabsf(m[1][k]) * h[1] + fabsf(m[2][k]) * h[2]) * by;
        at -= mc->center[k] / mc->scale;
        qlo[k] = at - reach;
        qhi[k] = at + reach;
    }
    float shift[3] = { m[0][3] - origin[0], m[1][3] - origin[1], m[2][3] - origin[2] };
    float blo[3] = { lo[0] - origin[0], lo[1] - origin[1], lo[2] - origin[2] };
    float bhi[3] = { hi[0] - origin[0], hi[1] - origin[1], hi[2] - origin[2] };

    int n = 0;
    BoxWalk walk;
    boxwalk_start(&walk, mc->nodes, qlo, qhi);
    for (const BoxNode *leaf; n < max && (leaf = boxwalk_next(&walk));)
        for (uint32_t i = 0; i < leaf->count && n < max; i++) {
            PhysTri *t = &out[n];
            place(mc, m, shift, leaf->first + i, t);
            /* In the tree's box, but not in this one? */
            n += overlaps(t->v[0].x, t->v[1].x, t->v[2].x, blo[0], bhi[0]) &&
                 overlaps(t->v[0].y, t->v[1].y, t->v[2].y, blo[1], bhi[1]) &&
                 overlaps(t->v[0].z, t->v[1].z, t->v[2].z, blo[2], bhi[2]);
        }
    return n;
}

float coltree_ray(const ModelCollision *mc, const float m[3][4], const float from[3],
                  const float dir[3], float max)
{
    float s2 = scale2(mc, m);
    if (s2 <= 0.0f)
        return max;
    float by = 1.0f / (s2 * mc->scale), start[3], way[3];
    float d[3] = { from[0] - m[0][3], from[1] - m[1][3], from[2] - m[2][3] };
    for (int k = 0; k < 3; k++) {
        start[k] =
            (m[0][k] * d[0] + m[1][k] * d[1] + m[2][k] * d[2]) * by - mc->center[k] / mc->scale;
        way[k] = (m[0][k] * dir[0] + m[1][k] * dir[1] + m[2][k] * dir[2]) * by;
    }
    float margin = 1.0f + LINE_MARGIN / (mc->scale * fpu_sqrtf(s2));
    float shift[3] = { -d[0], -d[1], -d[2] };
    V3 ray = { dir[0], dir[1], dir[2] };
    LineWalk walk;
    linewalk_start(&walk, mc->nodes, start, way, margin, max);
    for (const BoxNode *leaf; (leaf = linewalk_next(&walk));)
        for (uint32_t i = 0; i < leaf->count; i++) {
            PhysTri t;
            float at;
            place(mc, m, shift, leaf->first + i, &t);
            if (ray_hits_triangle(ray, &t, &at) && at < walk.max)
                walk.max = at;
        }
    return walk.max;
}

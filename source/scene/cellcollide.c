/* A cell's placed objects as triangles to walk against (physics/sweep.h):
 * each model's collision (scene/model.h), placed as the object is, near a
 * box around the player. */
#include <math.h>

#include "scene/assets.h"
#include "scene/cell.h"
#include "scene/gcl.h"

#define TREE_DEPTH 64

/* A point in the model's space to world space, relative to origin: the
 * translation less the origin first, so far from the world's origin the
 * small parts aren't rounded away. */
static V3 place(const f32 (*m)[4], const f32 shift[3], f32 x, f32 y, f32 z)
{
    V3 v = {
        m[0][0] * x + m[0][1] * y + m[0][2] * z + shift[0],
        m[1][0] * x + m[1][1] * y + m[1][2] * z + shift[1],
        m[2][0] * x + m[2][1] * y + m[2][2] * z + shift[2],
    };
    return v;
}

/* The triangles of one placed copy of a model near the box, by its tree:
 * the box, as a ball round it, goes into the model's 16-bit steps. */
static int collect_ref(const GclRef *ref, const ModelCollision *mc, const f32 center[3], f32 radius,
                       const f32 origin[3], PhysTri *out, int max)
{
    const f32(*m)[4] = ref->matrix;
    f32 s2 = m[0][0] * m[0][0] + m[1][0] * m[1][0] + m[2][0] * m[2][0];
    if (s2 <= 0.0f)
        return 0;
    f32 s = sqrtf(s2);
    f32 d[3] = { center[0] - m[0][3], center[1] - m[1][3], center[2] - m[2][3] };
    f32 q[3], r = radius / (s * mc->scale);
    for (int k = 0; k < 3; k++) {
        f32 local = (m[0][k] * d[0] + m[1][k] * d[1] + m[2][k] * d[2]) / s2;
        q[k] = (local - mc->center[k]) / mc->scale;
    }
    f32 shift[3] = { m[0][3] - origin[0], m[1][3] - origin[1], m[2][3] - origin[2] };

    int n = 0;
    u16 stack[TREE_DEPTH];
    int top = 0;
    stack[top++] = 0;
    while (top > 0 && n < max) {
        const CollisionNode *node = &mc->nodes[stack[--top]];
        if (q[0] + r < node->min[0] || q[0] - r > node->max[0] || q[1] + r < node->min[1] ||
            q[1] - r > node->max[1] || q[2] + r < node->min[2] || q[2] - r > node->max[2])
            continue;
        if (node->count) {
            for (u32 i = node->first; i < node->first + (u32)node->count && n < max; i++) {
                PhysTri *t = &out[n++];
                for (int k = 0; k < 3; k++) {
                    const s16 *v = mc->vertices[mc->triangles[i][k]];
                    t->v[k] =
                        place(m, shift, mc->center[0] + mc->scale * v[0],
                              mc->center[1] + mc->scale * v[1], mc->center[2] + mc->scale * v[2]);
                }
            }
            continue;
        }
        if (top + 2 > TREE_DEPTH)
            continue;                               /* deeper than the converter makes them */
        stack[top++] = node->first;                 /* the second child */
        stack[top++] = (u16)(node - mc->nodes + 1); /* the first, next */
    }
    return n;
}

int cell_collect_collision(const Cell *c, const f32 lo[3], const f32 hi[3], const f32 origin[3],
                           PhysTri *out, int max)
{
    if (!c->header)
        return 0;
    f32 center[3], radius2 = 0.0f;
    for (int k = 0; k < 3; k++) {
        center[k] = (lo[k] + hi[k]) * 0.5f;
        radius2 += (hi[k] - lo[k]) * (hi[k] - lo[k]) * 0.25f;
    }
    f32 radius = sqrtf(radius2);
    int n = 0;
    for (int i = 0; i < c->model_count && n < max; i++) {
        const Model *model = assets_model(c->model_ids[i]);
        ModelCollision mc;
        if (!model || !model_collision(model, &mc))
            continue;
        const GclModel *gm = &c->model_table[i];
        for (u32 r = gm->first_ref; r < gm->first_ref + gm->ref_count && n < max; r++) {
            if (c->ref_hidden[r])
                continue; /* disabled or deleted (world/worldstate.h) */
            const GclRef *ref = &c->refs[r];
            const f32(*m)[4] = ref->matrix;
            f32 s = sqrtf(m[0][0] * m[0][0] + m[1][0] * m[1][0] + m[2][0] * m[2][0]);
            const f32 *sc = mc.sphere_center;
            f32 dist2 = 0.0f;
            for (int k = 0; k < 3; k++) {
                f32 w = m[k][0] * sc[0] + m[k][1] * sc[1] + m[k][2] * sc[2] + m[k][3];
                /* The distance from the sphere's center to the box, per axis. */
                f32 out_k = w < lo[k] ? lo[k] - w : w > hi[k] ? w - hi[k] : 0.0f;
                dist2 += out_k * out_k;
            }
            f32 reach = mc.sphere_radius * s;
            if (dist2 > reach * reach)
                continue;
            n += collect_ref(ref, &mc, center, radius, origin, out + n, max - n);
        }
    }
    return n;
}

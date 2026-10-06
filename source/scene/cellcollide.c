/* A cell's placed objects as triangles to walk against (physics/sweep.h):
 * each model's collision (scene/model.h), placed as the object is, near a
 * box around the player. */
#include <math.h>

#include "core/log.h"
#include "physics/mover.h"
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
            if (c->ref_ids[r].flags & GCL_REF_NO_COLLISION)
                continue; /* an item: OpenMW gives them no collision */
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

/* The height of triangle t over (x, y), if it lies over it (seen from
 * above); its normal's upward part in *up. */
static bool height_over(const PhysTri *t, f32 x, f32 y, f32 *z, f32 *up)
{
    V3 a = t->v[0], b = t->v[1], c = t->v[2];
    f32 d = (b.y - c.y) * (a.x - c.x) + (c.x - b.x) * (a.y - c.y);
    if (fabsf(d) < 1e-6f)
        return false; /* upright: nothing to stand on */
    f32 u = ((b.y - c.y) * (x - c.x) + (c.x - b.x) * (y - c.y)) / d;
    f32 v = ((c.y - a.y) * (x - c.x) + (a.x - c.x) * (y - c.y)) / d;
    f32 w = 1.0f - u - v;
    if (u < -1e-4f || v < -1e-4f || w < -1e-4f)
        return false;
    *z = u * a.z + v * b.z + w * c.z;
    V3 e1 = { b.x - a.x, b.y - a.y, b.z - a.z }, e2 = { c.x - a.x, c.y - a.y, c.z - a.z };
    V3 n = { e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x };
    f32 len = sqrtf(n.x * n.x + n.y * n.y + n.z * n.z);
    *up = len > 0.0f ? fabsf(n.z) / len : 0.0f;
    return true;
}

int cell_log_below(const Cell *c, f32 x, f32 y, f32 z)
{
    /* The column, a slice at a time (the tree is searched by a ball); each
     * triangle is logged in the slice its height there is in. */
    static PhysTri tris[256];
    const f32 slice = 32.0f, walkable = cosf(MOVER_MAX_SLOPE * (f32)M_PI / 180.0f);
    if (!c->header)
        return 0;
    f32 origin[3] = { 0.0f, 0.0f, 0.0f };
    int found = 0;
    for (int i = 0; i < c->model_count; i++) {
        const Model *model = assets_model(c->model_ids[i]);
        ModelCollision mc;
        if (!model || !model_collision(model, &mc))
            continue;
        const GclModel *gm = &c->model_table[i];
        const char *name = (const char *)c->file + gm->name_offset;
        for (u32 r = gm->first_ref; r < gm->first_ref + gm->ref_count; r++) {
            if (c->ref_hidden[r] || (c->ref_ids[r].flags & GCL_REF_NO_COLLISION))
                continue;
            f32 last = -1e30f; /* a point on an edge two triangles share: once */
            for (f32 top = z + 16.0f; top > z - 2048.0f; top -= slice) {
                f32 center[3] = { x, y, top - slice * 0.5f };
                int n = collect_ref(&c->refs[r], &mc, center, slice, origin, tris, 256);
                for (int t = 0; t < n; t++) {
                    f32 h, up;
                    if (!height_over(&tris[t], x, y, &h, &up) || h > top || h <= top - slice ||
                        fabsf(h - last) < 0.05f)
                        continue;
                    last = h;
                    log_info("below", "  %s (object %u): a triangle at %.1f, %s (up %.2f)", name,
                             (unsigned)r, h, up >= walkable ? "walkable" : "too steep", up);
                    found++;
                }
            }
        }
    }
    return found;
}

/* Where the line from along dir enters the sphere (0 if it starts inside),
 * if it does. */
static bool ray_sphere(const f32 from[3], const f32 dir[3], const f32 center[3], f32 radius,
                       f32 *distance)
{
    f32 to[3], along = 0.0f, d2 = 0.0f;
    for (int k = 0; k < 3; k++) {
        to[k] = center[k] - from[k];
        along += to[k] * dir[k];
        d2 += to[k] * to[k];
    }
    f32 miss2 = d2 - along * along;
    if (miss2 > radius * radius)
        return false;
    f32 enter = along - sqrtf(radius * radius - miss2);
    if (enter + 2.0f * sqrtf(radius * radius - miss2) < 0.0f)
        return false; /* behind */
    *distance = fmaxf(enter, 0.0f);
    return true;
}

bool cell_ray(const Cell *c, const f32 from[3], const f32 dir[3], f32 max, bool doors_only,
              f32 *distance, u32 *ref_out)
{
    /* Along the line a slice at a time (the tree is searched by a ball). */
    static PhysTri tris[256];
    const f32 slice = 32.0f;
    if (!c->header)
        return false;
    f32 best = max;
    bool hit = false;
    V3 ray = { dir[0], dir[1], dir[2] };
    for (int i = 0; i < c->model_count; i++) {
        const Model *model = assets_model(c->model_ids[i]);
        ModelCollision mc;
        if (!model)
            continue;
        const GclModel *gm = &c->model_table[i];
        if (!model_collision(model, &mc)) {
            /* A door without collision: faced by its sphere. */
            for (u32 r = gm->first_ref; r < gm->first_ref + gm->ref_count && c->door_count; r++) {
                f32 d;
                if (!c->ref_hidden[r] && cell_door(c, r) &&
                    ray_sphere(from, dir, c->refs[r].center, c->refs[r].radius, &d) && d < best) {
                    best = d;
                    *ref_out = r;
                    hit = true;
                }
            }
            continue;
        }
        for (u32 r = gm->first_ref; r < gm->first_ref + gm->ref_count; r++) {
            if (c->ref_hidden[r] || (c->ref_ids[r].flags & GCL_REF_NO_COLLISION))
                continue;
            if (doors_only && !cell_door(c, r))
                continue;
            const GclRef *ref = &c->refs[r];
            const f32(*m)[4] = ref->matrix;
            f32 s = sqrtf(m[0][0] * m[0][0] + m[1][0] * m[1][0] + m[2][0] * m[2][0]);
            const f32 *sc = mc.sphere_center;
            f32 to[3], along = 0.0f;
            for (int k = 0; k < 3; k++) {
                to[k] = m[k][0] * sc[0] + m[k][1] * sc[1] + m[k][2] * sc[2] + m[k][3] - from[k];
                along += to[k] * dir[k];
            }
            along = fmaxf(0.0f, fminf(along, best));
            f32 miss2 = 0.0f;
            for (int k = 0; k < 3; k++) {
                f32 off = to[k] - dir[k] * along;
                miss2 += off * off;
            }
            f32 reach = mc.sphere_radius * s;
            if (miss2 > reach * reach)
                continue;
            for (f32 at = 0.0f; at < best; at += slice) {
                f32 center[3];
                for (int k = 0; k < 3; k++)
                    center[k] = from[k] + dir[k] * (at + slice * 0.5f);
                int n = collect_ref(ref, &mc, center, slice * 0.5f + 1.0f, from, tris, 256);
                for (int t = 0; t < n; t++) {
                    f32 d;
                    if (ray_hits_triangle(ray, &tris[t], &d) && d < best) {
                        best = d;
                        *ref_out = r;
                        hit = true;
                    }
                }
            }
        }
    }
    if (hit)
        *distance = best;
    return hit;
}

int cell_ref_collision(const Cell *c, u32 r, const f32 center[3], f32 radius, const f32 origin[3],
                       PhysTri *out, int max)
{
    if (!c->header || r >= c->ref_count)
        return 0;
    for (int i = 0; i < c->model_count; i++) {
        const GclModel *gm = &c->model_table[i];
        if (r < gm->first_ref || r - gm->first_ref >= gm->ref_count)
            continue;
        const Model *model = assets_model(c->model_ids[i]);
        ModelCollision mc;
        if (!model || !model_collision(model, &mc))
            return 0;
        return collect_ref(&c->refs[r], &mc, center, radius, origin, out, max);
    }
    return 0;
}

int cell_log_ray(const Cell *c, const f32 from[3], const f32 dir[3], f32 max)
{
    static PhysTri tris[256];
    const f32 slice = 32.0f;
    if (!c->header)
        return 0;
    int found = 0;
    V3 ray = { dir[0], dir[1], dir[2] };
    for (int i = 0; i < c->model_count; i++) {
        const GclModel *gm = &c->model_table[i];
        const char *name = (const char *)c->file + gm->name_offset;
        const Model *model = assets_model(c->model_ids[i]);
        ModelCollision mc;
        bool solid = model && model_collision(model, &mc);
        for (u32 r = gm->first_ref; r < gm->first_ref + gm->ref_count; r++) {
            const GclRef *ref = &c->refs[r];
            f32 enter;
            if (c->ref_hidden[r] || !ray_sphere(from, dir, ref->center, ref->radius, &enter) ||
                enter > max)
                continue;
            const GclDoor *door = cell_door(c, r);
            const char *what = !door                             ? ""
                               : (door->flags & GCL_DOOR_SWINGS) ? ", a door that swings"
                               : (door->flags & GCL_DOOR_LOCKED) ? ", a locked door"
                                                                 : ", a door";
            f32 best = max;
            bool hit = false;
            if (solid && !(c->ref_ids[r].flags & GCL_REF_NO_COLLISION)) {
                for (f32 at = 0.0f; at < max; at += slice) {
                    f32 center[3];
                    for (int k = 0; k < 3; k++)
                        center[k] = from[k] + dir[k] * (at + slice * 0.5f);
                    int n = collect_ref(ref, &mc, center, slice * 0.5f + 1.0f, from, tris, 256);
                    for (int t = 0; t < n; t++) {
                        f32 d;
                        if (ray_hits_triangle(ray, &tris[t], &d) && d < best) {
                            best = d;
                            hit = true;
                        }
                    }
                }
            }
            if (hit)
                log_info("face", "  %s (object %u%s): hit at %.0f", name, (unsigned)r, what, best);
            else
                log_info("face", "  %s (object %u%s): its sphere from %.0f, %s", name, (unsigned)r,
                         what, enter,
                         !solid                                         ? "no collision"
                         : (c->ref_ids[r].flags & GCL_REF_NO_COLLISION) ? "an item: no collision"
                                                                        : "its triangles missed");
            found++;
        }
    }
    return found;
}

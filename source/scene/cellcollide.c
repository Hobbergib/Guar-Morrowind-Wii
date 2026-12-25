/* A cell's placed objects as triangles to walk against (physics/sweep.h):
 * each model's collision (scene/model.h), placed as the object is, near a
 * box around the player. */
#include <math.h>

#include "core/fpu.h"
#include "core/log.h"
#include "physics/mover.h"
#include "physics/ray.h"
#include "scene/assets.h"
#include "scene/cell.h"
#include "scene/celltree.h"
#include "scene/gcl.h"

/* A placed object's collision, if it has any now: not hidden (disabled or
 * deleted: world/worldstate.h), not an item (OpenMW gives them none), and
 * its model loaded. */
static bool solid(const Cell *c, const CellSolid *at, ModelCollision *out)
{
    if (c->ref_hidden[at->ref] || (c->ref_ids[at->ref].flags & GCL_REF_NO_COLLISION))
        return false;
    const Model *model = assets_model(c->model_ids[at->model]);
    return model && model_collision(model, out);
}

/* The middle of a placed object's collision's sphere, in the world; returns
 * its radius. */
static f32 solid_sphere(const f32 m[3][4], const ModelCollision *mc, f32 center[3])
{
    const f32 *sc = mc->sphere_center;
    for (int k = 0; k < 3; k++)
        center[k] = m[k][0] * sc[0] + m[k][1] * sc[1] + m[k][2] * sc[2] + m[k][3];
    return mc->sphere_radius * fpu_sqrtf(m[0][0] * m[0][0] + m[1][0] * m[1][0] + m[2][0] * m[2][0]);
}

int cell_collect_collision(const Cell *c, const f32 lo[3], const f32 hi[3], const f32 origin[3],
                           PhysTri *out, int max)
{
    if (!c->header)
        return 0;
    const CellSolid *near;
    int n = 0, count = celltree_near(c, lo, hi, &near);
    for (int i = 0; i < count && n < max; i++) {
        ModelCollision mc;
        if (!solid(c, &near[i], &mc))
            continue;
        const f32(*m)[4] = c->refs[near[i].ref].matrix;
        f32 at[3], reach = solid_sphere(m, &mc, at), dist2 = 0.0f;
        for (int k = 0; k < 3; k++) {
            /* The distance from the sphere's center to the box, per axis. */
            f32 off = at[k] < lo[k] ? lo[k] - at[k] : at[k] > hi[k] ? at[k] - hi[k] : 0.0f;
            dist2 += off * off;
        }
        if (dist2 <= reach * reach)
            n += coltree_collect(&mc, m, lo, hi, origin, out + n, max - n);
    }
    return n;
}

void cell_actor_box(const GclActor *a, f32 yaw, f32 half[3], f32 offset[3])
{
    for (int k = 0; k < 3; k++) {
        half[k] = a->half[k];
        offset[k] = a->offset[k];
    }
    if (!(a->flags & GCL_ACTOR_BOX_TURNS))
        return;
    f32 s = sinf(yaw), c = cosf(yaw);
    half[0] = fabsf(c) * a->half[0] + fabsf(s) * a->half[1];
    half[1] = fabsf(s) * a->half[0] + fabsf(c) * a->half[1];
    offset[0] = c * a->offset[0] + s * a->offset[1];
    offset[1] = c * a->offset[1] - s * a->offset[0];
}

int cell_collect_actors(const Cell *c, const f32 lo[3], const f32 hi[3], const f32 origin[3],
                        f32 yaw, int except, PhysBox *out, int max)
{
    if (!c->header)
        return 0;
    int n = 0;
    for (u32 i = 0; i < c->actor_count && n < max; i++) {
        const GclActor *a = &c->actors[i];
        if (c->ref_hidden[a->ref] || (int)i == except)
            continue; /* disabled, deleted, or moved away */
        if (a->flags & GCL_ACTOR_DEAD)
            continue; /* OpenMW turns the dead's collision off */
        if (a->half[0] <= 0.0f || a->half[1] <= 0.0f || a->half[2] <= 0.0f)
            continue; /* no box: OpenMW gives it no collision */
        /* Where it is now: the drawn matrix follows moves (and settling),
         * and walking (scene/actors.c). */
        const f32(*m)[4] = c->refs[a->ref].matrix;
        f32 half[3], offset[3];
        cell_actor_box(a, atan2f(m[0][1], m[0][0]), half, offset);
        bool near = true;
        for (int k = 0; k < 3; k++) {
            f32 at = m[k][3] + offset[k];
            near = near && at + half[k] >= lo[k] && at - half[k] <= hi[k];
        }
        if (!near)
            continue;
        V3 at = { m[0][3] + offset[0] - origin[0], m[1][3] + offset[1] - origin[1],
                  m[2][3] + offset[2] - origin[2] };
        if (yaw != 0.0f) {
            f32 s = sinf(yaw), co = cosf(yaw);
            at = (V3){ co * at.x - s * at.y, s * at.x + co * at.y, at.z };
            cell_actor_box(a, atan2f(m[0][1], m[0][0]) - yaw, half, offset);
        }
        out[n].center = at;
        out[n].half = (V3){ half[0], half[1], half[2] };
        n++;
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
    f32 len = fpu_sqrtf(n.x * n.x + n.y * n.y + n.z * n.z);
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
                f32 lo[3] = { x - 1.0f, y - 1.0f, top - slice },
                    hi[3] = { x + 1.0f, y + 1.0f, top };
                int n = coltree_collect(&mc, c->refs[r].matrix, lo, hi, origin, tris, 256);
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

/* For the face log: where the line from along dir enters the sphere (0 if
 * it starts inside), if it does. */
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
    f32 enter = along - fpu_sqrtf(radius * radius - miss2);
    if (enter + 2.0f * fpu_sqrtf(radius * radius - miss2) < 0.0f)
        return false; /* behind */
    *distance = fpu_max(enter, 0.0f);
    return true;
}

/* How far along the line from from along dir (a unit vector) it meets a
 * placed object's collision, or limit if it doesn't before. */
static f32 solid_ray(const f32 m[3][4], const ModelCollision *mc, const f32 from[3],
                     const f32 dir[3], f32 limit)
{
    f32 at[3], reach = solid_sphere(m, mc, at), along = 0.0f, miss2 = 0.0f;
    for (int k = 0; k < 3; k++) {
        at[k] -= from[k];
        along += at[k] * dir[k];
    }
    along = fpu_max(0.0f, fpu_min(along, limit));
    for (int k = 0; k < 3; k++) {
        f32 off = at[k] - dir[k] * along;
        miss2 += off * off;
    }
    return miss2 <= reach * reach ? coltree_ray(mc, m, from, dir, limit) : limit;
}

/* How near something must be to count before what was met at distance: of
 * two as near, the first in the cell does, whichever was looked at first. */
static f32 to_beat(f32 distance, bool met, u32 met_ref, u32 ref)
{
    return met && ref < met_ref ? nextafterf(distance, INFINITY) : distance;
}

void cell_ray(const Cell *c, const f32 from[3], const f32 dir[3], f32 max, CellRayHits *out)
{
    out->hit = out->door_hit = false;
    out->distance = out->door_distance = max;
    if (!c->header)
        return;
    CellLine line;
    celltree_line(&line, c, from, dir, max);
    /* The nearest door may be set back behind something, never before the
     * nearest hit, as a door is one too: so the line goes on to it. */
    for (const CellSolid *s; (s = celltree_next(&line, &out->door_distance));) {
        const GclRef *ref = &c->refs[s->ref];
        bool door = cell_door(c, s->ref) != NULL;
        f32 near = to_beat(out->distance, out->hit, out->ref, s->ref);
        f32 near_door = to_beat(out->door_distance, out->door_hit, out->door_ref, s->ref);
        f32 limit = door ? near_door : near, d = limit;
        ModelCollision mc;
        if (solid(c, s, &mc)) {
            d = solid_ray(ref->matrix, &mc, from, dir, limit);
        } else if (door && !c->ref_hidden[s->ref] && assets_model(c->model_ids[s->model])) {
            /* A door without collision: faced by its sphere. */
            V3 to = { ref->center[0] - from[0], ref->center[1] - from[1],
                      ref->center[2] - from[2] };
            if (!ray_hits_sphere((V3){ dir[0], dir[1], dir[2] }, to, ref->radius, &d))
                d = limit;
        }
        if (d < near) {
            out->hit = true;
            out->ref = s->ref;
            out->distance = d;
        }
        if (door && d < near_door) {
            out->door_hit = true;
            out->door_ref = s->ref;
            out->door_distance = d;
        }
    }
}

f32 cell_nearest(const Cell *c, const f32 from[3], const f32 dir[3], f32 max, bool doors)
{
    if (!c->header)
        return max;
    CellLine line;
    celltree_line(&line, c, from, dir, max);
    for (const CellSolid *s; (s = celltree_next(&line, &max));) {
        ModelCollision mc;
        if (solid(c, s, &mc) && (doors || !cell_door(c, s->ref)))
            max = solid_ray(c->refs[s->ref].matrix, &mc, from, dir, max);
    }
    return max;
}

f32 cell_ref_nearest(const Cell *c, u32 r, const f32 from[3], const f32 dir[3], f32 max)
{
    int i = c->header && r < c->ref_count ? cell_ref_model(c, r) : -1;
    const Model *model = i >= 0 ? assets_model(c->model_ids[i]) : NULL;
    ModelCollision mc;
    if (!model || !model_collision(model, &mc))
        return max;
    return solid_ray(c->refs[r].matrix, &mc, from, dir, max);
}

int cell_ref_collision(const Cell *c, u32 r, const f32 lo[3], const f32 hi[3], const f32 origin[3],
                       PhysTri *out, int max)
{
    int i = c->header && r < c->ref_count ? cell_ref_model(c, r) : -1;
    const Model *model = i >= 0 ? assets_model(c->model_ids[i]) : NULL;
    ModelCollision mc;
    if (!model || !model_collision(model, &mc))
        return 0;
    return coltree_collect(&mc, c->refs[r].matrix, lo, hi, origin, out, max);
}

int cell_log_ray(const Cell *c, const f32 from[3], const f32 dir[3], f32 max)
{
    if (!c->header)
        return 0;
    int found = 0;
    for (int i = 0; i < c->model_count; i++) {
        const GclModel *gm = &c->model_table[i];
        const char *name = (const char *)c->file + gm->name_offset;
        const Model *model = assets_model(c->model_ids[i]);
        ModelCollision mc;
        bool collides = model && model_collision(model, &mc);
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
            if (collides && !(c->ref_ids[r].flags & GCL_REF_NO_COLLISION))
                best = coltree_ray(&mc, ref->matrix, from, dir, max);
            if (best < max)
                log_info("face", "  %s (object %u%s): hit at %.0f", name, (unsigned)r, what, best);
            else
                log_info("face", "  %s (object %u%s): its sphere from %.0f, %s", name, (unsigned)r,
                         what, enter,
                         !collides                                      ? "no collision"
                         : (c->ref_ids[r].flags & GCL_REF_NO_COLLISION) ? "an item: no collision"
                                                                        : "its triangles missed");
            found++;
        }
    }
    return found;
}

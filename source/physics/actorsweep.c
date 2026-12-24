#include <float.h>
#include <math.h>
#include <stdbool.h>

#include "core/fpu.h"
#include "physics/actorsweep.h"

static float axis(V3 v, int k)
{
    return k == 0 ? v.x : k == 1 ? v.y : v.z;
}

static V3 along(int k, float s)
{
    V3 v = { k == 0 ? s : 0.0f, k == 1 ? s : 0.0f, k == 2 ? s : 0.0f };
    return v;
}

/* Whether boxes of half sizes reach (the two added) with centers d apart
 * overlap or touch (Bullet's contact test: a distance of 0 or less). */
static bool overlapping(V3 d, V3 reach)
{
    return fabsf(d.x) <= reach.x && fabsf(d.y) <= reach.y && fabsf(d.z) <= reach.z;
}

/* Bullet's sweep of one box against another (the box at the origin, the
 * mover's start d from it): when they meet, and the way out of it there
 * (*normal). One that starts overlapping meets it at once, if it's moving
 * in deeper along the shortest way out. */
static bool meet(V3 d, V3 v, V3 reach, float *when, V3 *normal)
{
    if (overlapping(d, reach)) {
        int k = 0;
        float least = FLT_MAX;
        for (int i = 0; i < 3; i++) {
            float depth = axis(reach, i) - fabsf(axis(d, i));
            if (depth < least) {
                least = depth;
                k = i;
            }
        }
        float out = axis(d, k) < 0.0f ? -1.0f : 1.0f;
        if (axis(v, k) * out >= 0.0f)
            return false; /* coming out, or along it */
        *when = 0.0f;
        *normal = along(k, out);
        return true;
    }
    float enter = -FLT_MAX, leave = FLT_MAX;
    int k = -1;
    for (int i = 0; i < 3; i++) {
        float p = axis(d, i), s = axis(v, i), r = axis(reach, i);
        if (s == 0.0f) {
            if (fabsf(p) > r)
                return false;
            continue;
        }
        float t0 = (-r - p) / s, t1 = (r - p) / s;
        if (t0 > t1) {
            float t = t0;
            t0 = t1;
            t1 = t;
        }
        if (t0 > enter) {
            enter = t0;
            k = i;
        }
        if (t1 < leave)
            leave = t1;
    }
    if (k < 0 || enter > leave || enter < 0.0f || enter > 1.0f)
        return false;
    *when = enter;
    *normal = along(k, axis(v, k) > 0.0f ? -1.0f : 1.0f);
    return true;
}

void sweep_actors(V3 half, V3 me, V3 start, V3 end, const PhysBox *boxes, int count, Trace *out)
{
    V3 v = { end.x - start.x, end.y - start.y, end.z - start.z };
    for (int i = 0; i < count; i++) {
        const PhysBox *b = &boxes[i];
        V3 reach = { half.x + b->half.x, half.y + b->half.y, half.z + b->half.z };
        V3 d = { start.x - b->center.x, start.y - b->center.y, start.z - b->center.z };
        float when;
        V3 normal;
        if (!meet(d, v, reach, &when, &normal) || when >= out->fraction)
            continue;
        /* ActorConvexCallback: overlapping actors collide as cylinders,
         * only horizontally moving towards the other. */
        V3 apart = { me.x - b->center.x, me.y - b->center.y, me.z - b->center.z };
        if (overlapping(apart, reach)) {
            /* Worked out as OpenMW does: sliding along it is square to the
             * way out, so rounding decides, and only the same rounding
             * agrees (its motion is from minus to, in Bullet's doubles). */
            float l = fpu_sqrtf(apart.x * apart.x + apart.y * apart.y);
            V3 n = { 0.0f, 0.0f, 0.0f };
            if (l > 0.0f) {
                float inv = 1.0f / l;
                n.x = apart.x * inv;
                n.y = apart.y * inv;
            }
            float mx = (float)((double)start.x - (double)end.x);
            float my = (float)((double)start.y - (double)end.y);
            if (!(n.x * mx + n.y * my > 0.0f))
                continue;
            when = 0.0f;
            normal = n;
        }
        out->hit = true;
        out->actor = true;
        out->fraction = when;
        out->end = (V3){ start.x + v.x * when, start.y + v.y * when, start.z + v.z * when };
        out->normal = normal;
        out->point = out->end; /* not used for actors: nothing steps onto them */
    }
}

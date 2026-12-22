#include <float.h>
#include <math.h>
#include <string.h>

#include "physics/bulletcast.h"
#include "physics/sweep.h"

/* The exact test's box is this much bigger all round: Bullet stops 0.001
 * short of touching, and floats round. */
#define FILTER_SLACK 0.1f
#define SHORT_TRACE  2.1f /* ActorTracer::doTrace's fallbackLength */

static V3 v3(float x, float y, float z)
{
    V3 v = { x, y, z };
    return v;
}

static V3 add(V3 a, V3 b)
{
    return v3(a.x + b.x, a.y + b.y, a.z + b.z);
}

static V3 sub(V3 a, V3 b)
{
    return v3(a.x - b.x, a.y - b.y, a.z - b.z);
}

static V3 scale(V3 a, float s)
{
    return v3(a.x * s, a.y * s, a.z * s);
}

static float dot(V3 a, V3 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static V3 cross(V3 a, V3 b)
{
    return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

/* Whether the box (half sizes h, center at the origin) moving by v overlaps
 * triangle a b c at any time from 0 to latest (1: the whole move), by the
 * separating axis test: along each axis the box's center must lie within the
 * triangle's span widened by the box's reach. */
static bool could_touch(V3 h, V3 a, V3 b, V3 c, V3 v, float latest)
{
    V3 edges[3] = { sub(b, a), sub(c, b), sub(a, c) };
    V3 axes[13];
    int n = 0;
    axes[n++] = v3(1, 0, 0);
    axes[n++] = v3(0, 1, 0);
    axes[n++] = v3(0, 0, 1);
    axes[n++] = cross(edges[0], edges[1]);
    for (int i = 0; i < 3; i++) {
        axes[n++] = cross(edges[i], v3(1, 0, 0));
        axes[n++] = cross(edges[i], v3(0, 1, 0));
        axes[n++] = cross(edges[i], v3(0, 0, 1));
    }
    float enter = 0.0f, leave = latest;
    for (int k = 0; k < n; k++) {
        V3 L = axes[k]; /* any length: every number below has it alike */
        float p0 = dot(a, L), p1 = dot(b, L), p2 = dot(c, L);
        float r = h.x * fabsf(L.x) + h.y * fabsf(L.y) + h.z * fabsf(L.z);
        float lo = fminf(p0, fminf(p1, p2)) - r, hi = fmaxf(p0, fmaxf(p1, p2)) + r;
        float speed = dot(v, L);
        if (speed == 0.0f) {
            if (0.0f < lo || 0.0f > hi)
                return false; /* apart along it the whole time */
            continue;
        }
        float t0 = lo / speed, t1 = hi / speed;
        if (t0 > t1) {
            float t = t0;
            t0 = t1;
            t1 = t;
        }
        enter = fmaxf(enter, t0);
        leave = fminf(leave, t1);
        if (enter > leave)
            return false;
    }
    return true;
}

/* Triangle i as Bullet has it: its shape's middle, and its corners from
 * there. Exact: sums of floats, in doubles. *shape is the caller's place in
 * the shapes, as i goes up or down. */
static void as_shape(const PhysTris *tris, int i, int *shape, double center[3], double out[3][3])
{
    while (*shape < tris->shape_count && i >= tris->shapes[*shape].end)
        (*shape)++;
    while (*shape > 0 && i < tris->shapes[*shape - 1].end)
        (*shape)--;
    V3 c = *shape < tris->shape_count ? tris->shapes[*shape].center : v3(0, 0, 0);
    center[0] = c.x;
    center[1] = c.y;
    center[2] = c.z;
    const V3 *v = tris->list[i].v;
    for (int k = 0; k < 3; k++) {
        out[k][0] = (double)v[k].x + tris->origin.x - c.x;
        out[k][1] = (double)v[k].y + tris->origin.y - c.y;
        out[k][2] = (double)v[k].z + tris->origin.z - c.z;
    }
}

static bool apart(const PhysTri *t, V3 lo, V3 hi)
{
    const V3 *p = t->v;
    return fmaxf(p[0].x, fmaxf(p[1].x, p[2].x)) < lo.x ||
           fminf(p[0].x, fminf(p[1].x, p[2].x)) > hi.x ||
           fmaxf(p[0].y, fmaxf(p[1].y, p[2].y)) < lo.y ||
           fminf(p[0].y, fminf(p[1].y, p[2].y)) > hi.y ||
           fmaxf(p[0].z, fmaxf(p[1].z, p[2].z)) < lo.z ||
           fminf(p[0].z, fminf(p[1].z, p[2].z)) > hi.z;
}

/* btCollisionWorld::convexSweepTest with ActorConvexCallback, among
 * triangles: the closest hit, the last of those as close. Gone through from
 * the last, so that nothing is left to ask once one is met at the very
 * start: inside a plant of a hundred leaves, each would cost Bullet's search
 * for how deep it is (EPA), 80 ms a step in all. */
static bool cast(V3 half, const double from[3], const double to[3], const PhysTris *tris,
                 BulletHit *best)
{
    const V3 origin = tris->origin;
    const double motion[3] = { from[0] - to[0], from[1] - to[1], from[2] - to[2] };
    V3 start =
        v3((float)(from[0] - origin.x), (float)(from[1] - origin.y), (float)(from[2] - origin.z));
    V3 v = v3((float)-motion[0], (float)-motion[1], (float)-motion[2]);
    V3 h = v3(half.x + FILTER_SLACK, half.y + FILTER_SLACK, half.z + FILTER_SLACK);
    V3 lo = v3(start.x + fminf(v.x, 0.0f) - h.x, start.y + fminf(v.y, 0.0f) - h.y,
               start.z + fminf(v.z, 0.0f) - h.z);
    V3 hi = v3(start.x + fmaxf(v.x, 0.0f) + h.x, start.y + fmaxf(v.y, 0.0f) + h.y,
               start.z + fmaxf(v.z, 0.0f) + h.z);
    bool any = false;
    best->fraction = 1.0;
    int shape = tris->shape_count;
    for (int i = tris->count - 1; i >= 0 && best->fraction > 0.0; i--) {
        const V3 *p = tris->list[i].v;
        if (apart(&tris->list[i], lo, hi) ||
            !could_touch(h, sub(p[0], start), sub(p[1], start), sub(p[2], start), v,
                         (float)best->fraction))
            continue;
        double center[3], corners[3][3];
        as_shape(tris, i, &shape, center, corners);
        BulletHit hit;
        if (!bullet_cast(half, from, to, center, corners, &hit) || hit.fraction >= best->fraction)
            continue;
        if (motion[0] * hit.normal[0] + motion[1] * hit.normal[1] + motion[2] * hit.normal[2] <=
            0.0)
            continue; /* moving away from it, or along it */
        *best = hit;
        any = true;
    }
    return any;
}

void sweep_box(V3 half, V3 start, V3 end, bool short_first, const PhysTris *tris, Trace *out)
{
    const double from[3] = { start.x, start.y, start.z }, to[3] = { end.x, end.y, end.z };
    V3 way = sub(end, start);
    out->actor = false;
    out->hit = false;
    BulletHit hit;
    if (short_first) {
        double d[3] = { to[0] - from[0], to[1] - from[1], to[2] - from[2] };
        double far2 = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
        if (far2 > SHORT_TRACE * SHORT_TRACE * 2.0) {
            double near[3], by = 1.0 / sqrt(far2);
            for (int k = 0; k < 3; k++)
                near[k] = from[k] + d[k] * by * SHORT_TRACE;
            if (cast(half, from, near, tris, &hit)) {
                /* The fraction of the whole way. */
                double got[3] = { near[0] - from[0], near[1] - from[1], near[2] - from[2] };
                out->fraction = (float)hit.fraction;
                out->fraction *= (float)(sqrt(got[0] * got[0] + got[1] * got[1] + got[2] * got[2]) /
                                         sqrtf(dot(way, way)));
                out->hit = true;
            }
        }
    }
    if (!out->hit && cast(half, from, to, tris, &hit)) {
        out->fraction = (float)hit.fraction;
        out->hit = true;
    }
    if (!out->hit) {
        out->fraction = 1.0f;
        out->end = end;
        out->normal = v3(0, 0, 1);
        out->point = end;
        return;
    }
    out->end = add(scale(way, out->fraction), start);
    out->normal = v3((float)hit.normal[0], (float)hit.normal[1], (float)hit.normal[2]);
    out->point = v3((float)hit.point[0], (float)hit.point[1], (float)hit.point[2]);
}

bool ray_hits_triangle(V3 dir, const PhysTri *t, float *distance)
{
    V3 a = t->v[0];
    V3 e1 = sub(t->v[1], a), e2 = sub(t->v[2], a);
    V3 p = cross(dir, e2);
    float det = dot(e1, p);
    if (fabsf(det) < 1e-8f)
        return false; /* along the triangle */
    float inv = 1.0f / det;
    V3 s = scale(a, -1.0f);
    float u = dot(s, p) * inv;
    if (u < 0.0f || u > 1.0f)
        return false;
    V3 q = cross(s, e1);
    float v = dot(dir, q) * inv;
    if (v < 0.0f || u + v > 1.0f)
        return false;
    float d = dot(e2, q) * inv;
    if (d < 0.0f)
        return false;
    *distance = d;
    return true;
}

/* The least move that frees a box (half sizes h) at the origin from
 * triangle t, and its way (*normal); 0 if they're apart. */
static float box_triangle_out(V3 h, const PhysTri *t, V3 *normal)
{
    V3 a = t->v[0], b = t->v[1], c = t->v[2];
    V3 edges[3] = { sub(b, a), sub(c, b), sub(a, c) };
    V3 axes[13];
    int n = 0;
    axes[n++] = v3(1, 0, 0);
    axes[n++] = v3(0, 1, 0);
    axes[n++] = v3(0, 0, 1);
    axes[n++] = cross(edges[0], edges[1]);
    for (int i = 0; i < 3; i++) {
        axes[n++] = cross(edges[i], v3(1, 0, 0));
        axes[n++] = cross(edges[i], v3(0, 1, 0));
        axes[n++] = cross(edges[i], v3(0, 0, 1));
    }
    float least = FLT_MAX;
    *normal = v3(0, 0, 1);
    for (int k = 0; k < n; k++) {
        float l2 = dot(axes[k], axes[k]);
        if (l2 < 1e-12f)
            continue;
        V3 L = scale(axes[k], 1.0f / sqrtf(l2));
        float p0 = dot(a, L), p1 = dot(b, L), p2 = dot(c, L);
        float r = h.x * fabsf(L.x) + h.y * fabsf(L.y) + h.z * fabsf(L.z);
        /* How far the box must move along L to come out either way. */
        float back = r - fminf(p0, fminf(p1, p2)), ahead = fmaxf(p0, fmaxf(p1, p2)) + r;
        float out = fminf(back, ahead);
        if (out <= 0.0f)
            return 0.0f; /* apart (or only touching) along this axis */
        if (out < least) {
            least = out;
            *normal = ahead < back ? L : scale(L, -1.0f);
        }
    }
    return least;
}

float box_triangle_depth(V3 h, const PhysTri *t)
{
    V3 normal;
    return box_triangle_out(h, t, &normal);
}

void box_contacts(V3 half, V3 center, V3 velocity, const PhysTris *tris, BoxContacts *out)
{
    const double at[3] = { center.x, center.y, center.z };
    V3 near = sub(center, tris->origin);
    V3 h = v3(half.x + FILTER_SLACK, half.y + FILTER_SLACK, half.z + FILTER_SLACK);
    V3 lo = sub(near, h), hi = add(near, h);
    memset(out, 0, sizeof *out);
    int shape = 0;
    for (int i = 0; i < tris->count; i++) {
        if (apart(&tris->list[i], lo, hi))
            continue;
        double middle[3], corners[3][3], distance, normal[3];
        as_shape(tris, i, &shape, middle, corners);
        if (!bullet_touch(half, at, middle, corners, &distance, normal))
            continue;
        /* Moving the way it would push us out: not in the way. */
        if (normal[0] * velocity.x + normal[1] * velocity.y + normal[2] * velocity.z > 0.0)
            continue;
        for (int k = 0; k < 3; k++) {
            double delta = normal[k] * -distance;
            out->sum[k] += delta;
            out->max[k] = fmax(out->max[k], fabs(delta));
        }
        out->distance = fmin(out->distance, distance);
    }
}

bool ray_hits_sphere(V3 dir, V3 center, float radius, float *distance)
{
    float along = dot(center, dir);
    float d2 = dot(center, center);
    float miss2 = d2 - along * along;
    if (along <= 0.0f || miss2 > radius * radius)
        return false; /* behind, or passing it by */
    if (d2 > radius * radius) {
        *distance = along - sqrtf(radius * radius - miss2); /* where it goes in */
        return true;
    }
    /* From inside, only looking at its middle (any way counts otherwise). */
    if (miss2 > radius * radius * 0.25f)
        return false;
    *distance = 0.0f;
    return true;
}

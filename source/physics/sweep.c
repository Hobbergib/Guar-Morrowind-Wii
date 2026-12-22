#include <float.h>
#include <math.h>

#include "physics/sweep.h"

/* Touches this close together count as at once (an edge two triangles
 * share): the later one in the list is kept, as Bullet keeps the last
 * triangle it meets at the same fraction (BridgeTriangleConvexcastCallback
 * accepts hitFraction <= the closest so far). Within one shape the list is
 * in Bullet's order (physics/landgrid.h for the land); across objects and
 * inside a mesh's tree Bullet's order isn't known here. */
#define SAME_TIME 1e-5f
/* The touch point is looked for this far round the box. */
#define TOUCH_SLACK 0.5f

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

/* When the box (half sizes h, center at the origin) moving by v first
 * touches triangle a b c, by the separating axis test: along each axis the
 * box's center must lie within the triangle's span widened by the box's
 * reach; the touch is when the last axis starts to overlap. False if it
 * never does within the move, or if the box moves away from (or along)
 * what it touches. */
static bool touch_triangle(V3 h, V3 a, V3 b, V3 c, V3 v, float *t_out, V3 *normal_out)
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
    float t_enter = -FLT_MAX, t_exit = FLT_MAX;
    V3 normal = v3(0, 0, 1);
    /* Already touching or overlapping: the contact's normal is along the
     * axis the box overlaps least on, facing the box (Bullet's, under
     * OpenMW), not the axis it moves along. */
    float least = FLT_MAX;
    V3 least_normal = v3(0, 0, 1);
    for (int k = 0; k < n; k++) {
        float l2 = dot(axes[k], axes[k]);
        if (l2 < 1e-12f)
            continue; /* an edge along a box axis: no axis */
        V3 L = scale(axes[k], 1.0f / sqrtf(l2));
        float p0 = dot(a, L), p1 = dot(b, L), p2 = dot(c, L);
        float r = h.x * fabsf(L.x) + h.y * fabsf(L.y) + h.z * fabsf(L.z);
        float lo = fminf(p0, fminf(p1, p2)) - r, hi = fmaxf(p0, fmaxf(p1, p2)) + r;
        float speed = dot(v, L);
        float below = -lo, above = hi; /* how far in from each end, at the start */
        if (fminf(below, above) < least) {
            least = fminf(below, above);
            least_normal = above < below ? L : scale(L, -1.0f);
        }
        if (fabsf(speed) < 1e-9f) {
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
        if (t0 > t_enter) {
            t_enter = t0;
            normal = speed > 0.0f ? scale(L, -1.0f) : L; /* facing the box */
        }
        if (t1 < t_exit)
            t_exit = t1;
        if (t_enter > t_exit)
            return false;
    }
    /* A touch only at the very end isn't a hit: Bullet keeps hits closer
     * than the closest so far, which starts at the end. */
    if (t_enter >= 1.0f || t_exit < 0.0f)
        return false;
    if (t_enter <= 0.0f)
        normal = least_normal;
    if (dot(v, normal) >= 0.0f)
        return false; /* moving away from it, or along it */
    *t_out = fmaxf(t_enter, 0.0f);
    *normal_out = normal;
    return true;
}

/* Keeps the part of polygon p (count points) on the side of the plane
 * where component axis is at most limit (sign 1) or at least it (sign -1). */
static int clip(V3 *p, int count, int axis, float limit, float sign, V3 *out)
{
    int m = 0;
    for (int i = 0; i < count; i++) {
        V3 a = p[i], b = p[(i + 1) % count];
        float da = sign * ((&a.x)[axis] - limit), db = sign * ((&b.x)[axis] - limit);
        if (da <= 0.0f)
            out[m++] = a;
        if ((da < 0.0f && db > 0.0f) || (da > 0.0f && db < 0.0f))
            out[m++] = add(a, scale(sub(b, a), da / (da - db)));
    }
    return m;
}

/* Where the box at center touches the triangle: the lowest point of the
 * triangle's part within the box (widened a little), else its corner
 * nearest the box. */
static V3 touch_point(V3 h, V3 center, const PhysTri *t)
{
    V3 poly[12] = { t->v[0], t->v[1], t->v[2] }, tmp[12];
    int m = 3;
    for (int axis = 0; axis < 3 && m > 0; axis++) {
        float c = (&center.x)[axis], r = (&h.x)[axis] + TOUCH_SLACK;
        m = clip(poly, m, axis, c + r, 1.0f, tmp);
        m = clip(tmp, m, axis, c - r, -1.0f, poly);
    }
    if (m > 0) {
        V3 low = poly[0];
        for (int i = 1; i < m; i++)
            if (poly[i].z < low.z)
                low = poly[i];
        return low;
    }
    V3 best = t->v[0];
    for (int i = 1; i < 3; i++) {
        V3 d = sub(t->v[i], center), e = sub(best, center);
        if (dot(d, d) < dot(e, e))
            best = t->v[i];
    }
    return best;
}

void sweep_box(V3 half, V3 start, V3 end, const PhysTri *tris, int count, Trace *out)
{
    V3 v = sub(end, start);
    out->hit = false;
    out->actor = false;
    out->fraction = 1.0f;
    out->end = end;
    out->normal = v3(0, 0, 1);
    out->point = end;

    V3 lo = v3(fminf(start.x, end.x) - half.x, fminf(start.y, end.y) - half.y,
               fminf(start.z, end.z) - half.z);
    V3 hi = v3(fmaxf(start.x, end.x) + half.x, fmaxf(start.y, end.y) + half.y,
               fmaxf(start.z, end.z) + half.z);
    float best_t = 2.0f;
    V3 best_normal = v3(0, 0, 1);
    int best = -1;
    for (int i = 0; i < count; i++) {
        const V3 *p = tris[i].v;
        if (fmaxf(p[0].x, fmaxf(p[1].x, p[2].x)) < lo.x ||
            fminf(p[0].x, fminf(p[1].x, p[2].x)) > hi.x ||
            fmaxf(p[0].y, fmaxf(p[1].y, p[2].y)) < lo.y ||
            fminf(p[0].y, fminf(p[1].y, p[2].y)) > hi.y ||
            fmaxf(p[0].z, fmaxf(p[1].z, p[2].z)) < lo.z ||
            fminf(p[0].z, fminf(p[1].z, p[2].z)) > hi.z)
            continue;
        float t;
        V3 n;
        if (!touch_triangle(half, sub(p[0], start), sub(p[1], start), sub(p[2], start), v, &t, &n))
            continue;
        bool sooner = t < best_t - SAME_TIME;
        bool same = fabsf(t - best_t) <= SAME_TIME;
        if (sooner || same) {
            best_t = sooner ? t : fminf(t, best_t);
            best_normal = n;
            best = i;
        }
    }
    if (best < 0)
        return;
    out->hit = true;
    out->fraction = best_t;
    out->end = add(start, scale(v, best_t));
    out->normal = best_normal;
    out->point = touch_point(half, out->end, &tris[best]);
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

void box_contacts(V3 half, V3 center, V3 velocity, const PhysTri *tris, int count, BoxContacts *out)
{
    out->distance = 0.0f;
    out->normal = out->sum = out->max = v3(0, 0, 0);
    for (int i = 0; i < count; i++) {
        PhysTri t = { { sub(tris[i].v[0], center), sub(tris[i].v[1], center),
                        sub(tris[i].v[2], center) } };
        V3 normal;
        float depth = box_triangle_out(half, &t, &normal);
        if (depth <= 0.0f)
            continue;
        /* Moving the way it would push us out: not in the way. */
        if (dot(normal, velocity) > 0.0f)
            continue;
        V3 delta = scale(normal, depth);
        out->sum = add(out->sum, delta);
        out->max.x = fmaxf(out->max.x, fabsf(delta.x));
        out->max.y = fmaxf(out->max.y, fabsf(delta.y));
        out->max.z = fmaxf(out->max.z, fabsf(delta.z));
        if (-depth < out->distance) {
            out->distance = -depth;
            out->normal = normal;
        }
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

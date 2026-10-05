#include <math.h>

#include "physics/sweep.h"

/* In ellipsoid space (the body is a sphere of radius 1): how far the body
 * stays from what it touches, so the next move doesn't start inside it. */
#define VERY_CLOSE 0.005f
#define MAX_SLIDES 5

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

static V3 mul(V3 a, V3 b)
{
    return v3(a.x * b.x, a.y * b.y, a.z * b.z);
}

static float dot(V3 a, V3 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static V3 cross(V3 a, V3 b)
{
    return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

static float length(V3 a)
{
    return sqrtf(dot(a, a));
}

static V3 normalize(V3 a)
{
    float l = length(a);
    return l > 0.0f ? scale(a, 1.0f / l) : a;
}

typedef struct Hit {
    bool found;
    float t;  /* fraction of the move */
    V3 point; /* where the sphere touches, in ellipsoid space */
    V3 face;  /* the triangle's normal, toward the sphere (ellipsoid space) */
} Hit;

/* Touches this close together count as at once (an edge two triangles share). */
#define SAME_TIME 1e-4f

/* The smallest root of a t^2 + b t + c in (0, max). A sphere that already
 * overlaps the corner or edge is handled by the callers (stopped at once if
 * it's going deeper). */
static bool lowest_root(float a, float b, float c, float max, float *root)
{
    if (fabsf(a) < 1e-12f)
        return false;
    float det = b * b - 4.0f * a * c;
    if (det < 0.0f)
        return false;
    float s = sqrtf(det);
    float r1 = (-b - s) / (2.0f * a), r2 = (-b + s) / (2.0f * a);
    if (r1 > r2) {
        float t = r1;
        r1 = r2;
        r2 = t;
    }
    if (r1 > 0.0f && r1 < max) {
        *root = r1;
        return true;
    }
    return false;
}

/* Whether p (on the triangle's plane, or off it along the normal: that part
 * cancels out) lies inside the triangle. */
static bool inside(V3 p, V3 a, V3 b, V3 c)
{
    V3 e0 = sub(c, a), e1 = sub(b, a), e2 = sub(p, a);
    float d00 = dot(e0, e0), d01 = dot(e0, e1), d02 = dot(e0, e2);
    float d11 = dot(e1, e1), d12 = dot(e1, e2);
    float denom = d00 * d11 - d01 * d01;
    if (fabsf(denom) < 1e-12f)
        return false;
    float u = (d11 * d02 - d01 * d12) / denom;
    float v = (d00 * d12 - d01 * d02) / denom;
    return u >= 0.0f && v >= 0.0f && u + v <= 1.0f;
}

/* The unit sphere at base moving by vel against one triangle (ellipsoid
 * space): keeps the earliest touch in hit. */
static void test_triangle(V3 p1, V3 p2, V3 p3, V3 base, V3 vel, float vel2, Hit *hit)
{
    V3 n = cross(sub(p2, p1), sub(p3, p1));
    float nl = length(n);
    if (nl < 1e-12f)
        return;
    n = scale(n, 1.0f / nl);
    float d = dot(n, sub(base, p1));
    if (d < 0.0f) { /* both sides count: face the side the sphere is on */
        n = scale(n, -1.0f);
        d = -d;
    }
    float ndv = dot(n, vel);
    if (ndv >= 0.0f)
        return;                                          /* moving away from it, or along it */
    float t0 = (1.0f - d) / ndv, t1 = (-1.0f - d) / ndv; /* touch and leave the plane */
    if (t0 > 1.0f || t1 < 0.0f)
        return;
    if (t0 < 0.0f)
        t0 = 0.0f;

    float t = hit->found ? hit->t + SAME_TIME : 1.0f;
    bool found = false;
    V3 point = { 0 };
    V3 on_plane = add(sub(base, n), scale(vel, t0));
    if (t0 < t && inside(on_plane, p1, p2, p3)) {
        found = true;
        t = t0;
        point = on_plane;
    } else {
        /* The corners: |base + t vel - p| = 1. */
        V3 ps[3] = { p1, p2, p3 };
        float root;
        for (int i = 0; i < 3; i++) {
            float b = 2.0f * dot(vel, sub(base, ps[i]));
            float c = dot(sub(ps[i], base), sub(ps[i], base)) - 1.0f;
            if (c < 0.0f && b < 0.0f) {
                t = 0.0f; /* already overlapping it, and going deeper */
                found = true;
                point = ps[i];
            } else if (lowest_root(vel2, b, c, t, &root)) {
                t = root;
                found = true;
                point = ps[i];
            }
        }
        /* The edges: the distance to the edge's line is 1, inside the edge. */
        for (int i = 0; i < 3; i++) {
            V3 a = ps[i], edge = sub(ps[(i + 1) % 3], a), to = sub(a, base);
            float e2 = dot(edge, edge), ev = dot(edge, vel), et = dot(edge, to);
            float qa = e2 * -vel2 + ev * ev;
            float qb = e2 * (2.0f * dot(vel, to)) - 2.0f * ev * et;
            float qc = e2 * (1.0f - dot(to, to)) + et * et;
            /* qa t^2 + qb t + qc is e2 (1 - distance^2): above 0 inside. */
            float f0 = e2 > 1e-12f ? -et / e2 : -1.0f;
            if (qc > 0.0f && qb > 0.0f && f0 >= 0.0f && f0 <= 1.0f) {
                t = 0.0f; /* already overlapping it, and going deeper */
                found = true;
                point = add(a, scale(edge, f0));
            } else if (e2 > 1e-12f && lowest_root(qa, qb, qc, t, &root)) {
                float f = (ev * root - et) / e2;
                if (f >= 0.0f && f <= 1.0f) {
                    t = root;
                    found = true;
                    point = add(a, scale(edge, f));
                }
            }
        }
    }
    if (!found)
        return;
    /* At the same time as the touch already found (two triangles sharing
     * the edge touched): keep the one facing most upward, so standing on a
     * step's edge counts as standing on the step. */
    if (hit->found && fabsf(t - hit->t) < SAME_TIME && n.z <= hit->face.z)
        return;
    hit->found = true;
    hit->t = t;
    hit->point = point;
    hit->face = n;
}

/* The earliest touch for the sphere at base moving by vel (ellipsoid
 * space), over every triangle near the way. */
static Hit nearest(V3 inv, V3 base, V3 vel, const PhysTri *tris, int count)
{
    Hit hit = { 0 };
    float vel2 = dot(vel, vel);
    V3 end = add(base, vel);
    V3 lo =
        v3(fminf(base.x, end.x) - 1.0f, fminf(base.y, end.y) - 1.0f, fminf(base.z, end.z) - 1.0f);
    V3 hi =
        v3(fmaxf(base.x, end.x) + 1.0f, fmaxf(base.y, end.y) + 1.0f, fmaxf(base.z, end.z) + 1.0f);
    for (int i = 0; i < count; i++) {
        V3 a = mul(tris[i].v[0], inv), b = mul(tris[i].v[1], inv), c = mul(tris[i].v[2], inv);
        if (fmaxf(a.x, fmaxf(b.x, c.x)) < lo.x || fminf(a.x, fminf(b.x, c.x)) > hi.x ||
            fmaxf(a.y, fmaxf(b.y, c.y)) < lo.y || fminf(a.y, fminf(b.y, c.y)) > hi.y ||
            fmaxf(a.z, fmaxf(b.z, c.z)) < lo.z || fminf(a.z, fminf(b.z, c.z)) > hi.z)
            continue;
        test_triangle(a, b, c, base, vel, vel2, &hit);
    }
    return hit;
}

/* A plane's normal in ellipsoid space, as a world-space normal. */
static V3 world_normal(V3 n, V3 inv)
{
    return normalize(mul(n, inv));
}

static V3 inverse(V3 radii)
{
    return v3(1.0f / radii.x, 1.0f / radii.y, 1.0f / radii.z);
}

float sweep_cast(const SweepBody *body, V3 center, V3 move, const PhysTri *tris, int count,
                 SweepContact *contact)
{
    V3 inv = inverse(body->radii);
    V3 base = mul(center, inv), vel = mul(move, inv);
    Hit h = nearest(inv, base, vel, tris, count);
    if (contact)
        contact->hit = h.found;
    if (!h.found)
        return 1.0f;
    float vl = length(vel);
    float t = vl > 0.0f ? fmaxf(0.0f, h.t - VERY_CLOSE / vl) : 0.0f;
    if (contact) {
        V3 at = add(base, scale(vel, h.t));
        contact->normal = world_normal(normalize(sub(at, h.point)), inv);
        contact->face = world_normal(h.face, inv);
        contact->point = mul(h.point, body->radii);
    }
    return t;
}

float sweep_move(const SweepBody *body, V3 *center, V3 move, float min_up, const PhysTri *tris,
                 int count, SweepContact *contact)
{
    V3 inv = inverse(body->radii);
    V3 start = *center;
    V3 pos = mul(*center, inv), vel = mul(move, inv);
    if (contact)
        contact->hit = false;
    for (int i = 0; i < MAX_SLIDES; i++) {
        float vl = length(vel);
        if (vl < VERY_CLOSE)
            break;
        Hit h = nearest(inv, pos, vel, tris, count);
        if (!h.found) {
            pos = add(pos, vel);
            break;
        }
        float dist = h.t * vl;
        V3 dir = scale(vel, 1.0f / vl);
        V3 base = pos, point = h.point;
        if (dist >= VERY_CLOSE) {
            base = add(pos, scale(dir, dist - VERY_CLOSE));
            point = sub(point, scale(dir, VERY_CLOSE));
        }
        /* Slide: what's left of the move, along the plane through the touch
         * point that faces the sphere's center. */
        V3 n = normalize(sub(base, point));
        if (world_normal(n, inv).z < min_up) {
            V3 flat = v3(n.x, n.y, 0.0f); /* too steep: a vertical wall */
            if (length(flat) > 1e-4f)
                n = normalize(flat);
        }
        V3 dest = add(pos, vel);
        dest = sub(dest, scale(n, dot(n, sub(dest, point))));
        vel = sub(dest, point);
        pos = base;
        if (contact) {
            contact->hit = true;
            contact->normal = world_normal(n, inv);
            contact->face = world_normal(h.face, inv);
            contact->point = mul(h.point, body->radii);
        }
    }
    *center = mul(pos, body->radii);
    return length(sub(*center, start));
}

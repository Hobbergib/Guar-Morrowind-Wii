#include <math.h>

#include "core/fpu.h"
#include "physics/ray.h"

static V3 sub(V3 a, V3 b)
{
    return (V3){ a.x - b.x, a.y - b.y, a.z - b.z };
}

static float dot(V3 a, V3 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static V3 cross(V3 a, V3 b)
{
    return (V3){ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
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
    V3 s = { -a.x, -a.y, -a.z };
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

bool ray_hits_sphere(V3 dir, V3 center, float radius, float *distance)
{
    float along = dot(center, dir);
    float d2 = dot(center, center);
    float miss2 = d2 - along * along;
    if (along <= 0.0f || miss2 > radius * radius)
        return false; /* behind, or passing it by */
    if (d2 > radius * radius) {
        *distance = along - fpu_sqrtf(radius * radius - miss2); /* where it goes in */
        return true;
    }
    /* From inside, only looking at its middle (any way counts otherwise). */
    if (miss2 > radius * radius * 0.25f)
        return false;
    *distance = 0.0f;
    return true;
}

bool ray_hits_box(V3 dir, V3 center, V3 half, float *distance)
{
    const float d[3] = { dir.x, dir.y, dir.z }, c[3] = { center.x, center.y, center.z },
                h[3] = { half.x, half.y, half.z };
    float in = 0.0f, out = INFINITY;
    for (int k = 0; k < 3; k++) {
        if (fabsf(d[k]) < 1e-9f) {
            if (fabsf(c[k]) > h[k])
                return false; /* along its side, outside it */
            continue;
        }
        const float near = c[k] - copysignf(h[k], d[k]), far = c[k] + copysignf(h[k], d[k]);
        in = fmaxf(in, near / d[k]);
        out = fminf(out, far / d[k]);
    }
    if (in > out)
        return false;
    *distance = in;
    return true;
}

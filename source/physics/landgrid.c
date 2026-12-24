#include <math.h>

#include "core/fpu.h"
#include "physics/landgrid.h"

/* Square (qx, qy) split along 0-3 (along) or 1-2, its corners numbered
 * 0 (qx, qy), 1 (qx + 1, qy), 2 (qx, qy + 1), 3 (qx + 1, qy + 1): first the
 * triangle west of the diagonal, then the east one, their corners as
 * Bullet's processAllTriangles lists them (clockwise from above): the last
 * bits of what its GJK finds go by that order. */
static void split(int qx, int qy, bool along, int out[2][3][2])
{
    static const int k_along[2][3] = { { 0, 2, 3 }, { 0, 3, 1 } };
    static const int k_across[2][3] = { { 0, 2, 1 }, { 1, 2, 3 } };
    const int(*tri)[3] = along ? k_along : k_across;
    for (int t = 0; t < 2; t++)
        for (int i = 0; i < 3; i++) {
            out[t][i][0] = qx + (tri[t][i] & 1);
            out[t][i][1] = qy + (tri[t][i] >> 1);
        }
}

void landgrid_square(int qx, int qy, int out[2][3][2])
{
    split(qx, qy, !landgrid_flipped(qx, qy), out);
}

void landgrid_ray_square(int qx, int qy, int out[2][3][2])
{
    split(qx, qy, landgrid_flipped(qx, qy), out);
}

float landgrid_height(int qx, int qy, float ax, float ay, float h00, float h10, float h01,
                      float h11)
{
    if (landgrid_flipped(qx, qy))
        return ax + ay < 1.0f ? h00 + (h10 - h00) * ax + (h01 - h00) * ay
                              : h11 + (h01 - h11) * (1.0f - ax) + (h10 - h11) * (1.0f - ay);
    return ay > ax ? h00 + (h11 - h01) * ax + (h01 - h00) * ay
                   : h00 + (h10 - h00) * ax + (h11 - h10) * ay;
}

int landgrid_fans(unsigned mask, int first[2], int count[2])
{
    mask &= 0xFu;
    if (mask == 0xFu) {
        first[0] = 0;
        count[0] = 4;
        return 1;
    }
    int n = 0;
    for (int k = 0; k < 4 && n < 2; k++) {
        bool in = mask & (1u << k), before = mask & (1u << ((k + 3) & 3));
        if (!in || before)
            continue; /* not where a run starts */
        int c = 0;
        while (c < 4 && (mask & (1u << ((k + c) & 3))))
            c++;
        first[n] = k;
        count[n++] = c;
    }
    return n;
}

int landgrid_fan_vertices(int cx, int cy, int first, int count, int out[10][2])
{
    /* Round the center counterclockwise from +x: square k is between ring
     * vertices 2k and 2k + 2. */
    static const int k_ring[8][2] = { { 1, 0 },  { 1, 1 },   { 0, 1 },  { -1, 1 },
                                      { -1, 0 }, { -1, -1 }, { 0, -1 }, { 1, -1 } };
    int n = 0;
    out[n][0] = cx;
    out[n++][1] = cy;
    for (int j = 2 * first; j <= 2 * (first + count); j++) {
        out[n][0] = cx + k_ring[j & 7][0];
        out[n++][1] = cy + k_ring[j & 7][1];
    }
    return n;
}

static int collect(const int16_t *heights, float height_unit, float x0, float y0, const float lo[3],
                   const float hi[3], const float origin[3], PhysTri *out, int max, bool ray)
{
    if (max <= 0)
        return 0;
    int qx0 = (int)floorf((lo[0] - x0) / LANDGRID_QUAD_SIZE);
    int qx1 = (int)floorf((hi[0] - x0) / LANDGRID_QUAD_SIZE);
    int qy0 = (int)floorf((lo[1] - y0) / LANDGRID_QUAD_SIZE);
    int qy1 = (int)floorf((hi[1] - y0) / LANDGRID_QUAD_SIZE);
    if (qx0 < 0)
        qx0 = 0;
    if (qy0 < 0)
        qy0 = 0;
    if (qx1 > LANDGRID_QUADS - 1)
        qx1 = LANDGRID_QUADS - 1;
    if (qy1 > LANDGRID_QUADS - 1)
        qy1 = LANDGRID_QUADS - 1;
    int n = 0;
    for (int qy = qy0; qy <= qy1; qy++) {
        for (int qx = qx0; qx <= qx1; qx++) {
            V3 c[4]; /* (qx, qy), (qx + 1, qy), (qx, qy + 1), (qx + 1, qy + 1) */
            float top = -1e30f, bottom = 1e30f;
            for (int k = 0; k < 4; k++) {
                int vx = qx + (k & 1), vy = qy + (k >> 1);
                c[k].x = x0 + (float)vx * LANDGRID_QUAD_SIZE - origin[0];
                c[k].y = y0 + (float)vy * LANDGRID_QUAD_SIZE - origin[1];
                c[k].z = (float)heights[vy * LANDGRID_VERTS + vx] * height_unit - origin[2];
                top = fpu_max(top, c[k].z);
                bottom = fpu_min(bottom, c[k].z);
            }
            if (top < lo[2] - origin[2] || bottom > hi[2] - origin[2])
                continue;
            if (n + 2 > max)
                return n;
            int tri[2][3][2];
            if (ray)
                landgrid_ray_square(qx, qy, tri);
            else
                landgrid_square(qx, qy, tri);
            for (int t = 0; t < 2; t++) {
                for (int i = 0; i < 3; i++)
                    out[n].v[i] = c[(tri[t][i][0] - qx) + 2 * (tri[t][i][1] - qy)];
                n++;
            }
        }
    }
    return n;
}

int landgrid_collect(const int16_t *heights, float height_unit, float x0, float y0,
                     const float lo[3], const float hi[3], const float origin[3], PhysTri *out,
                     int max)
{
    return collect(heights, height_unit, x0, y0, lo, hi, origin, out, max, false);
}

int landgrid_collect_ray(const int16_t *heights, float height_unit, float x0, float y0,
                         const float lo[3], const float hi[3], const float origin[3], PhysTri *out,
                         int max)
{
    return collect(heights, height_unit, x0, y0, lo, hi, origin, out, max, true);
}

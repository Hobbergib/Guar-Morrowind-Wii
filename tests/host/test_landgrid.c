/* physics/landgrid.c: the land's checkerboard split (OpenMW's), the fans
 * that draw it, the heights on it, and the triangles collided with. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "physics/landgrid.h"

/* Twice the signed area of (a, b, c) seen from above: above 0 is
 * counterclockwise. */
static int area2(const int a[2], const int b[2], const int c[2])
{
    return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
}

/* A triangle as a sorted list of its corners, to compare as sets. */
typedef struct Key {
    int v[3]; /* y * 100 + x each, sorted */
} Key;

static Key key_of(const int t[3][2])
{
    Key k;
    for (int i = 0; i < 3; i++)
        k.v[i] = t[i][1] * 100 + t[i][0];
    for (int i = 1; i < 3; i++)
        for (int j = i; j > 0 && k.v[j - 1] > k.v[j]; j--) {
            int tmp = k.v[j];
            k.v[j] = k.v[j - 1];
            k.v[j - 1] = tmp;
        }
    return k;
}

static bool same(Key a, Key b)
{
    return memcmp(&a, &b, sizeof a) == 0;
}

/* Bullet's btHeightfieldTerrainShape with diamond subdivision (OpenMW's
 * land), as tools/physref printed it from Bullet 3.24: the square at
 * (0, 0) splits from (0, 0) to (1, 1), the ones next to it the other way,
 * and so on. */
/* Whether square t's two triangles, counterclockwise and half the square
 * each, share the diagonal from (x, y) to (x + 1, y + 1). */
static bool main_diagonal(const int t[2][3][2])
{
    assert(area2(t[0][0], t[0][1], t[0][2]) == -1);
    assert(area2(t[1][0], t[1][1], t[1][2]) == -1);
    int shared = 0, ends[2][2];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            if (t[0][i][0] == t[1][j][0] && t[0][i][1] == t[1][j][1]) {
                assert(shared < 2);
                ends[shared][0] = t[0][i][0];
                ends[shared++][1] = t[0][i][1];
            }
    assert(shared == 2);
    assert(ends[0][0] != ends[1][0] && ends[0][1] != ends[1][1]);
    return (ends[0][0] - ends[1][0]) == (ends[0][1] - ends[1][1]);
}

static void test_checkerboard(void)
{
    assert(!landgrid_flipped(0, 0));
    assert(landgrid_flipped(1, 0));
    assert(landgrid_flipped(0, 1));
    assert(!landgrid_flipped(1, 1));
    assert(!landgrid_flipped(63, 63));
    assert(landgrid_flipped(63, 0));
    for (int qy = 0; qy < LANDGRID_QUADS; qy++)
        for (int qx = 0; qx < LANDGRID_QUADS; qx++) {
            int t[2][3][2];
            landgrid_square(qx, qy, t);
            /* The diagonal both share is the one the checkerboard says, so
             * its ends have an even x + y, as fans need. */
            assert(main_diagonal(t) == !landgrid_flipped(qx, qy));
            /* Bullet's box sweeps meet the triangle west of the diagonal
             * first: the one holding (qx, qy + 1). */
            bool west = false;
            for (int i = 0; i < 3; i++)
                west |= t[0][i][0] == qx && t[0][i][1] == qy + 1;
            assert(west);
            /* Bullet's rays split the other way. */
            int r[2][3][2];
            landgrid_ray_square(qx, qy, r);
            assert(main_diagonal(r) == landgrid_flipped(qx, qy));
        }
}

/* Every mask of squares round every fan center draws exactly those squares'
 * triangles, each once, counterclockwise. */
static void test_fans(void)
{
    for (int cy = 1; cy < LANDGRID_QUADS; cy += 2)
        for (int cx = 1; cx < LANDGRID_QUADS; cx += 2)
            for (unsigned mask = 0; mask < 16; mask++) {
                Key want[8];
                int wants = 0;
                for (int k = 0; k < 4; k++) {
                    if (!(mask & (1u << k)))
                        continue;
                    int qx, qy, t[2][3][2];
                    landgrid_fan_square(cx, cy, k, &qx, &qy);
                    assert(qx >= 0 && qy >= 0 && qx < LANDGRID_QUADS && qy < LANDGRID_QUADS);
                    landgrid_square(qx, qy, t);
                    want[wants++] = key_of(t[0]);
                    want[wants++] = key_of(t[1]);
                }
                int first[2], count[2];
                int fans = landgrid_fans(mask, first, count);
                assert(mask != 0xF || fans == 1);
                int got = 0;
                bool used[8] = { false };
                for (int f = 0; f < fans; f++) {
                    int v[10][2];
                    int n = landgrid_fan_vertices(cx, cy, first[f], count[f], v);
                    assert(n == 2 * count[f] + 2);
                    assert(v[0][0] == cx && v[0][1] == cy);
                    for (int i = 1; i + 1 < n; i++) {
                        int t[3][2] = { { v[0][0], v[0][1] },
                                        { v[i][0], v[i][1] },
                                        { v[i + 1][0], v[i + 1][1] } };
                        assert(area2(t[0], t[1], t[2]) == 1); /* GX: (0, i, i + 1) */
                        Key k = key_of(t);
                        bool found = false;
                        for (int w = 0; w < wants && !found; w++)
                            if (!used[w] && same(want[w], k)) {
                                used[w] = true;
                                found = true;
                            }
                        assert(found);
                        got++;
                    }
                }
                assert(got == wants);
            }
}

/* Heights follow the triangles: the plane through the triangle the point
 * is in, the same on either side of the diagonal. */
static void test_heights(void)
{
    const float h[2][2] = { { 10.0f, 40.0f }, { -20.0f, 70.0f } }; /* [y][x] */
    for (int qy = 0; qy < 2; qy++)
        for (int qx = 0; qx < 2; qx++) {
            int t[2][3][2];
            landgrid_square(qx, qy, t);
            for (int sy = 0; sy <= 8; sy++)
                for (int sx = 0; sx <= 8; sx++) {
                    float ax = sx / 8.0f, ay = sy / 8.0f;
                    float got = landgrid_height(qx, qy, ax, ay, h[0][0], h[0][1], h[1][0], h[1][1]);
                    /* By barycentric weights on whichever triangle holds it. */
                    bool matched = false;
                    for (int k = 0; k < 2 && !matched; k++) {
                        float px[3], py[3], pz[3];
                        for (int i = 0; i < 3; i++) {
                            px[i] = (float)(t[k][i][0] - qx);
                            py[i] = (float)(t[k][i][1] - qy);
                            pz[i] = h[t[k][i][1] - qy][t[k][i][0] - qx];
                        }
                        float d =
                            (py[1] - py[2]) * (px[0] - px[2]) + (px[2] - px[1]) * (py[0] - py[2]);
                        float w0 =
                            ((py[1] - py[2]) * (ax - px[2]) + (px[2] - px[1]) * (ay - py[2])) / d;
                        float w1 =
                            ((py[2] - py[0]) * (ax - px[2]) + (px[0] - px[2]) * (ay - py[2])) / d;
                        float w2 = 1.0f - w0 - w1;
                        if (w0 < -1e-5f || w1 < -1e-5f || w2 < -1e-5f)
                            continue;
                        float want = w0 * pz[0] + w1 * pz[1] + w2 * pz[2];
                        assert(fabsf(got - want) < 1e-3f);
                        matched = true;
                    }
                    assert(matched);
                }
        }
    /* A ridge along one diagonal: on a flipped square the middle is low. */
    assert(fabsf(landgrid_height(0, 0, 0.5f, 0.5f, 0, 0, 0, 100) - 50.0f) < 1e-4f);
    assert(fabsf(landgrid_height(1, 0, 0.5f, 0.5f, 0, 0, 0, 100) - 0.0f) < 1e-4f);
}

/* The triangles collided with: the squares the box reaches, at their
 * heights, relative to the origin, split as drawn. */
static void test_collect(void)
{
    static int16_t heights[LANDGRID_VERTS * LANDGRID_VERTS];
    for (int y = 0; y < LANDGRID_VERTS; y++)
        for (int x = 0; x < LANDGRID_VERTS; x++)
            heights[y * LANDGRID_VERTS + x] = (int16_t)((x * 7 + y * 13) % 50 - 20);
    const float x0 = -8192.0f, y0 = 4096.0f * 2.0f;
    const float lo[3] = { x0 + 128.0f * 10 + 5, y0 + 128.0f * 20 + 5, -1000 };
    const float hi[3] = { x0 + 128.0f * 11 + 5, y0 + 128.0f * 20 + 6, 1000 };
    const float origin[3] = { x0 + 1300.0f, y0 + 2600.0f, 50.0f };
    PhysTri out[16];
    int n = landgrid_collect(heights, 8.0f, x0, y0, lo, hi, origin, out, 16);
    assert(n == 4); /* squares (10, 20) and (11, 20) */
    for (int s = 0; s < 2; s++) {
        int qx = 10 + s, qy = 20, t[2][3][2];
        landgrid_square(qx, qy, t);
        for (int k = 0; k < 2; k++)
            for (int i = 0; i < 3; i++) {
                const V3 *v = &out[2 * s + k].v[i];
                int vx = t[k][i][0], vy = t[k][i][1];
                assert(fabsf(v->x - (x0 + vx * 128.0f - origin[0])) < 1e-3f);
                assert(fabsf(v->y - (y0 + vy * 128.0f - origin[1])) < 1e-3f);
                assert(fabsf(v->z - (heights[vy * LANDGRID_VERTS + vx] * 8.0f - origin[2])) <
                       1e-3f);
            }
    }
    /* For a ray, the same squares split the other way. */
    PhysTri ray[16];
    assert(landgrid_collect_ray(heights, 8.0f, x0, y0, lo, hi, origin, ray, 16) == 4);
    for (int s = 0; s < 2; s++) {
        int qx = 10 + s, qy = 20, t[2][3][2];
        landgrid_ray_square(qx, qy, t);
        for (int k = 0; k < 2; k++)
            for (int i = 0; i < 3; i++) {
                const V3 *v = &ray[2 * s + k].v[i];
                int vx = t[k][i][0], vy = t[k][i][1];
                assert(fabsf(v->x - (x0 + vx * 128.0f - origin[0])) < 1e-3f);
                assert(fabsf(v->y - (y0 + vy * 128.0f - origin[1])) < 1e-3f);
                assert(fabsf(v->z - (heights[vy * LANDGRID_VERTS + vx] * 8.0f - origin[2])) <
                       1e-3f);
            }
    }
    /* Above all of it: nothing. Room for less than a square: nothing. */
    const float high_lo[3] = { lo[0], lo[1], 1000 }, high_hi[3] = { hi[0], hi[1], 2000 };
    assert(landgrid_collect(heights, 8.0f, x0, y0, high_lo, high_hi, origin, out, 16) == 0);
    assert(landgrid_collect(heights, 8.0f, x0, y0, lo, hi, origin, out, 1) == 0);
    assert(landgrid_collect(heights, 8.0f, x0, y0, lo, hi, origin, out, 3) == 2);
}

int main(void)
{
    test_checkerboard();
    test_fans();
    test_heights();
    test_collect();
    printf("landgrid: all tests passed\n");
    return 0;
}

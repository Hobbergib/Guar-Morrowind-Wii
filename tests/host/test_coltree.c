/* Host tests for physics/coltree.c and boxtree.c: the triangles of a placed
 * model inside a box, and how far along a line the nearest is, checked
 * against looking at every triangle, for random meshes, placements, boxes
 * and lines; and a narrow column over a big floor collects only what's under
 * it (the player put on the ground through a door). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "physics/coltree.h"
#include "physics/ray.h"

static int s_failures;

#define CHECK(cond)                                                                  \
    do {                                                                             \
        if (!(cond)) {                                                               \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            s_failures++;                                                            \
        }                                                                            \
    } while (0)

#define MAX_TRIS  10000
#define MAX_NODES 4096
#define LEAF      8

static int16_t s_verts[MAX_TRIS * 3][3];
static uint16_t s_tris[MAX_TRIS][3];
static uint16_t s_order[MAX_TRIS], s_sorted[MAX_TRIS][3];
static BoxNode s_nodes[MAX_NODES];
static int s_node_count, s_vert_count, s_tri_count, s_order_count;
static int s_sort_axis;
static PhysTri s_out[MAX_TRIS], s_all[MAX_TRIS];

static unsigned s_seed = 1;
static float rnd(void)
{
    s_seed = s_seed * 1103515245u + 12345u;
    return (float)((s_seed >> 8) & 0xFFFF) / 65535.0f;
}

static int centroid(int t, int axis)
{
    return s_verts[s_tris[t][0]][axis] + s_verts[s_tris[t][1]][axis] + s_verts[s_tris[t][2]][axis];
}

static int by_axis(const void *a, const void *b)
{
    return centroid(*(const uint16_t *)a, s_sort_axis) -
           centroid(*(const uint16_t *)b, s_sort_axis);
}

/* As tools/converter/collision.py's build_tree: median splits, depth first. */
static int build(uint16_t *items, int count)
{
    int at = s_node_count++;
    BoxNode *n = &s_nodes[at];
    for (int k = 0; k < 3; k++) {
        n->min[k] = INT16_MAX;
        n->max[k] = INT16_MIN;
    }
    for (int i = 0; i < count; i++)
        for (int c = 0; c < 3; c++)
            for (int k = 0; k < 3; k++) {
                int16_t v = s_verts[s_tris[items[i]][c]][k];
                if (v < n->min[k])
                    n->min[k] = v;
                if (v > n->max[k])
                    n->max[k] = v;
            }
    if (count <= LEAF) {
        n->first = (uint16_t)s_order_count;
        n->count = (uint16_t)count;
        for (int i = 0; i < count; i++)
            s_order[s_order_count++] = items[i];
        return at;
    }
    int span[3];
    for (int k = 0; k < 3; k++)
        span[k] = n->max[k] - n->min[k];
    s_sort_axis = span[0] >= span[1] && span[0] >= span[2] ? 0 : span[1] >= span[2] ? 1 : 2;
    qsort(items, (size_t)count, sizeof *items, by_axis);
    build(items, count / 2);
    int second = build(items + count / 2, count - count / 2);
    s_nodes[at].first = (uint16_t)second;
    s_nodes[at].count = 0;
    return at;
}

static void finish(ModelCollision *mc, float scale)
{
    static uint16_t items[MAX_TRIS];
    for (int i = 0; i < s_tri_count; i++)
        items[i] = (uint16_t)i;
    s_node_count = s_order_count = 0;
    build(items, s_tri_count);
    for (int i = 0; i < s_tri_count; i++)
        for (int c = 0; c < 3; c++)
            s_sorted[i][c] = s_tris[s_order[i]][c];
    mc->center[0] = mc->center[1] = mc->center[2] = 0.0f;
    mc->scale = scale;
    mc->vertices = (const int16_t(*)[3])s_verts;
    mc->triangles = (const uint16_t(*)[3])s_sorted;
    mc->nodes = s_nodes;
    mc->vertex_count = (uint32_t)s_vert_count;
    mc->triangle_count = (uint32_t)s_tri_count;
    mc->node_count = (uint32_t)s_node_count;
}

/* A placement: rotation about Z, Y, X by these angles, then a scale, then
 * a move. */
static void placement(float m[3][4], float rx, float ry, float rz, float s, float tx, float ty,
                      float tz)
{
    float ca = cosf(rx), sa = sinf(rx), cb = cosf(ry), sb = sinf(ry), cc = cosf(rz), sc = sinf(rz);
    float r[3][3] = {
        { cb * cc, -cb * sc, sb },
        { ca * sc + sa * sb * cc, ca * cc - sa * sb * sc, -sa * cb },
        { sa * sc - ca * sb * cc, sa * cc + ca * sb * sc, ca * cb },
    };
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 3; k++)
            m[i][k] = r[i][k] * s;
    }
    m[0][3] = tx;
    m[1][3] = ty;
    m[2][3] = tz;
}

/* Every triangle placed, relative to origin (by the same sums, so that a line
 * along an edge goes the same way): the answer to check against. */
static void place_all(const ModelCollision *mc, float m[3][4], const float origin[3])
{
    for (int i = 0; i < s_tri_count; i++)
        for (int c = 0; c < 3; c++) {
            const int16_t *v = mc->vertices[mc->triangles[i][c]];
            float p[3] = { mc->center[0] + mc->scale * v[0], mc->center[1] + mc->scale * v[1],
                           mc->center[2] + mc->scale * v[2] };
            float *w = &s_all[i].v[c].x;
            for (int k = 0; k < 3; k++)
                w[k] = m[k][0] * p[0] + m[k][1] * p[1] + m[k][2] * p[2] + (m[k][3] - origin[k]);
        }
}

/* Whether the triangle's bounds overlap lo..hi grown by grow. */
static int overlaps(const PhysTri *t, const float lo[3], const float hi[3], float grow)
{
    for (int k = 0; k < 3; k++) {
        float a = (&t->v[0].x)[k], b = (&t->v[1].x)[k], c = (&t->v[2].x)[k];
        if (fmaxf(a, fmaxf(b, c)) < lo[k] - grow || fminf(a, fminf(b, c)) > hi[k] + grow)
            return 0;
    }
    return 1;
}

static int same_tri(const PhysTri *a, const PhysTri *b)
{
    for (int c = 0; c < 3; c++)
        if (fabsf(a->v[c].x - b->v[c].x) > 1e-3f || fabsf(a->v[c].y - b->v[c].y) > 1e-3f ||
            fabsf(a->v[c].z - b->v[c].z) > 1e-3f)
            return 0;
    return 1;
}

/* A random mesh: 300 small triangles in a 4000-step cube, placed. */
static void random_model(ModelCollision *mc, float m[3][4])
{
    s_vert_count = s_tri_count = 0;
    for (int t = 0; t < 300; t++) {
        int cx = (int)(rnd() * 4000) - 2000, cy = (int)(rnd() * 4000) - 2000;
        int cz = (int)(rnd() * 4000) - 2000;
        for (int c = 0; c < 3; c++) {
            s_verts[s_vert_count][0] = (int16_t)(cx + (int)(rnd() * 200) - 100);
            s_verts[s_vert_count][1] = (int16_t)(cy + (int)(rnd() * 200) - 100);
            s_verts[s_vert_count][2] = (int16_t)(cz + (int)(rnd() * 200) - 100);
            s_tris[t][c] = (uint16_t)s_vert_count++;
        }
        s_tri_count++;
    }
    finish(mc, 0.25f);
    placement(m, rnd() * 6.3f, rnd() * 1.2f - 0.6f, rnd() * 6.3f, 0.5f + rnd() * 1.5f,
              rnd() * 2000 - 1000, rnd() * 2000 - 1000, rnd() * 500);
}

static void test_matches_every_triangle(void)
{
    ModelCollision mc;
    int checked = 0, found_total = 0;
    for (int round = 0; round < 40; round++) {
        float m[3][4];
        random_model(&mc, m);
        float origin[3] = { m[0][3] + 13.0f, m[1][3] - 7.0f, m[2][3] + 3.0f };
        place_all(&mc, m, origin);
        for (int b = 0; b < 20; b++) {
            float lo[3], hi[3], wlo[3], whi[3];
            for (int k = 0; k < 3; k++) {
                float c = m[k][3] + rnd() * 1000 - 500, half = 20 + rnd() * 300;
                wlo[k] = c - half;
                whi[k] = c + half;
                lo[k] = wlo[k] - origin[k];
                hi[k] = whi[k] - origin[k];
            }
            int n = coltree_collect(&mc, m, wlo, whi, origin, s_out, MAX_TRIS);
            found_total += n;
            /* Everything found overlaps the box... */
            for (int i = 0; i < n; i++)
                CHECK(overlaps(&s_out[i], lo, hi, 0.01f));
            /* ...and everything that clearly overlaps it is found. */
            for (int i = 0; i < s_tri_count; i++) {
                if (!overlaps(&s_all[i], lo, hi, -0.01f))
                    continue;
                checked++;
                int found = 0;
                for (int j = 0; j < n && !found; j++)
                    found = same_tri(&s_all[i], &s_out[j]);
                CHECK(found);
            }
        }
    }
    printf("  coltree: %d triangles in boxes checked, %d found in all\n", checked, found_total);
    CHECK(checked > 100);
}

/* A floor of 8,192 triangles (64 x 64 quads of 16 units), and a column
 * 60 wide and 8,000 deep over it, as when the player is put on the ground:
 * only the few triangles under the column come back. */
static void test_narrow_column(void)
{
    ModelCollision mc;
    s_vert_count = s_tri_count = 0;
    for (int y = 0; y <= 64; y++)
        for (int x = 0; x <= 64; x++) {
            s_verts[s_vert_count][0] = (int16_t)(x * 64 - 2048);
            s_verts[s_vert_count][1] = (int16_t)(y * 64 - 2048);
            s_verts[s_vert_count][2] = 0;
            s_vert_count++;
        }
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) {
            uint16_t a = (uint16_t)(y * 65 + x), b = a + 1, c = a + 65, d = a + 66;
            s_tris[s_tri_count][0] = a;
            s_tris[s_tri_count][1] = d;
            s_tris[s_tri_count++][2] = c;
            s_tris[s_tri_count][0] = a;
            s_tris[s_tri_count][1] = b;
            s_tris[s_tri_count++][2] = d;
        }
    finish(&mc, 0.25f);
    float m[3][4];
    placement(m, 0, 0, 0.3f, 1.0f, 100.0f, 200.0f, 50.0f);
    float origin[3] = { 130.0f, 230.0f, 70.0f };
    float lo[3] = { 100.0f, 200.0f, -8000.0f }, hi[3] = { 160.0f, 260.0f, 200.0f };
    int n = coltree_collect(&mc, m, lo, hi, origin, s_out, 2048);
    printf("  coltree: a 60-wide column over 8,192 floor triangles: %d of them\n", n);
    CHECK(n > 0 && n < 64);
    /* Truncated at max, never past it. */
    float wide_lo[3] = { -3000, -3000, 40 }, wide_hi[3] = { 3000, 3000, 60 };
    CHECK(coltree_collect(&mc, m, wide_lo, wide_hi, origin, s_out, 100) == 100);
}

/* The nearest triangle a line meets, looking at every one. */
static float nearest_of_all(const ModelCollision *mc, float m[3][4], const float from[3],
                            const float dir[3], float max)
{
    place_all(mc, m, from);
    V3 ray = { dir[0], dir[1], dir[2] };
    for (int i = 0; i < s_tri_count; i++) {
        float d;
        if (ray_hits_triangle(ray, &s_all[i], &d) && d < max)
            max = d;
    }
    return max;
}

static void test_lines(void)
{
    ModelCollision mc;
    int lines = 0, met = 0;
    for (int round = 0; round < 60; round++) {
        float m[3][4];
        random_model(&mc, m);
        for (int l = 0; l < 200; l++) {
            /* From round the model or inside it, toward one of its corners
             * or near it; every tenth straight along an axis. */
            float from[3], dir[3], far2 = 0.0f, max = 200.0f + rnd() * 3000.0f;
            const int16_t *v = s_verts[(int)(rnd() * (float)(s_vert_count - 1))];
            for (int k = 0; k < 3; k++) {
                float at = m[k][0] * v[0] + m[k][1] * v[1] + m[k][2] * v[2];
                at = m[k][3] + mc.scale * at + rnd() * 60 - 30;
                from[k] = m[k][3] + rnd() * 3000 - 1500;
                dir[k] = at - from[k];
                if (l % 10 == 0 && k != l / 10 % 3) {
                    from[k] = at;
                    dir[k] = 0.0f;
                }
                far2 += dir[k] * dir[k];
            }
            for (int k = 0; k < 3; k++)
                dir[k] /= sqrtf(far2);
            float want = nearest_of_all(&mc, m, from, dir, max);
            float got = coltree_ray(&mc, m, from, dir, max);
            CHECK(got == want);
            lines++;
            met += want < max;
        }
    }
    printf("  coltree: %d lines checked, %d met a triangle\n", lines, met);
    CHECK(met > lines / 20);
}

static void test_damaged_trees(void)
{
    BoxNode nodes[3] = { { { 0, 0, 0 }, { 9, 9, 9 }, 2, 0 },
                         { { 0, 0, 0 }, { 4, 9, 9 }, 0, 5 },
                         { { 5, 0, 0 }, { 9, 9, 9 }, 5, 3 } };
    CHECK(boxtree_valid(nodes, 3, 8));
    CHECK(!boxtree_valid(nodes, 3, 7)); /* a leaf's things past the last */
    CHECK(!boxtree_valid(nodes, 2, 8)); /* a child past the last node */
    CHECK(!boxtree_valid(nodes, 0, 0));
    nodes[0].first = 0; /* its own child: it would go round for ever */
    CHECK(!boxtree_valid(nodes, 3, 8));
}

int main(void)
{
    test_matches_every_triangle();
    test_lines();
    test_damaged_trees();
    test_narrow_column();
    if (s_failures) {
        fprintf(stderr, "coltree: %d checks failed\n", s_failures);
        return 1;
    }
    printf("coltree: all tests passed\n");
    return 0;
}

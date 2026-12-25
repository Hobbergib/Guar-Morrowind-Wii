/* ai/pathgrid.c: the nearest points, the shortest way between two (against
 * trying them all), parts that don't meet, one-way links, and damaged grids
 * refused. tools/airef compares it with OpenMW's own code. */
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "gridmaker.h"

static int s_failures;

#define CHECK(cond)                                                 \
    do {                                                            \
        if (!(cond)) {                                              \
            printf("%s:%d: FAIL: %s\n", __FILE__, __LINE__, #cond); \
            s_failures++;                                           \
        }                                                           \
    } while (0)

static _Alignas(4) uint8_t s_data[GRID_BYTES];

/* What OpenMW reckons a way by: not how far apart, but along each axis. */
static float apart(const PathGrid *g, int a, int b)
{
    V3 p = pathgrid_point(g, a), q = pathgrid_point(g, b);
    return fabsf(p.x - q.x) + fabsf(p.y - q.y) + fabsf(p.z - q.z);
}

static float length_of(const PathGrid *g, const uint16_t *path, int count)
{
    float sum = 0.0f;
    for (int i = 1; i < count; i++) {
        const GridPoint *p = &g->points[path[i - 1]];
        bool linked = false;
        for (int k = 0; k < p->links; k++)
            linked = linked || g->links[p->first + k] == path[i];
        CHECK(linked);
        sum += apart(g, path[i - 1], path[i]);
    }
    return sum;
}

/* A square with a side cut short, where 0 to 3 may go either way round; and
 * two more points on their own, the second only led to (not a part with the
 * first, then: OpenMW wants a way back). */
static void test_ways(void)
{
    const int32_t points[][3] = { { 0, 0, 0 },     { 100, 0, 0 }, { 0, 90, 0 },
                                  { 100, 100, 0 }, { 900, 0, 0 }, { 900, 50, 10 } };
    const uint16_t parts[] = { 0, 0, 0, 0, 1, 2 };
    const int links[][8] = { { 1, 2, -1 }, { 0, 3, -1 }, { 0, 3, -1 },
                             { 1, 2, -1 }, { 5, -1 },    { -1 } };
    uint32_t size = make_grid(s_data, points, parts, 6, links);
    PathGrid g;
    CHECK(pathgrid_open(&g, s_data, size, 1000, -2000));
    V3 p = pathgrid_point(&g, 3);
    CHECK(p.x == 1100.0f && p.y == -1900.0f && p.z == 0.0f);

    uint16_t path[8];
    int n = pathgrid_search(&g, 0, 3, path, 8);
    CHECK(n == 3 && path[0] == 0 && path[2] == 3);
    CHECK(pathgrid_search(&g, 0, 0, path, 8) == 1);
    CHECK(pathgrid_search(&g, 0, 4, path, 8) == 0);
    CHECK(pathgrid_search(&g, 4, 5, path, 8) == 0);
    path[2] = 77;
    CHECK(pathgrid_search(&g, 0, 3, path, 2) == 3 && path[2] == 77); /* no room for all of it */

    CHECK(pathgrid_closest(&g, (V3){ 1090.0f, -1890.0f, 40.0f }) == 3);
    bool closest;
    /* Near the point on its own: from the square, the nearest it leads to. */
    V3 far = { 1880.0f, -2000.0f, 0.0f };
    CHECK(pathgrid_closest(&g, far) == 4);
    CHECK(pathgrid_closest_reachable(&g, far, 0, &closest) == 1 && !closest);
    CHECK(pathgrid_closest_reachable(&g, far, 4, &closest) == 4 && closest);
}

/* Random grids: every way there is is found, and nearly always the shortest:
 * OpenMW's search leaves a point where it is in its list when it finds a
 * better way to it, so now and then it takes one a little longer. */
static void test_shortest(void)
{
    enum { N = 24 };
    static int32_t points[N][3];
    static int links[N][8];
    static float best[N][N];
    uint16_t parts[N] = { 0 }, path[N];
    int ways = 0, longer = 0;
    for (int round = 0; round < 200; round++) {
        srand((unsigned)round);
        for (int i = 0; i < N; i++) {
            for (int k = 0; k < 3; k++)
                points[i][k] = rand() % (k == 2 ? 300 : 4000);
            for (int k = 0; k < 8; k++)
                links[i][k] = k < 3 ? rand() % N : -1;
        }
        for (int i = 0; i < N; i++)
            links[i][3] = (i + 1) % N; /* a ring, so that it's all one part */
        uint32_t size =
            make_grid(s_data, (const int32_t(*)[3])points, parts, N, (const int(*)[8])links);
        PathGrid g;
        CHECK(pathgrid_open(&g, s_data, size, 0, 0));
        for (int i = 0; i < N; i++)
            for (int j = 0; j < N; j++) {
                best[i][j] = i == j ? 0.0f : FLT_MAX;
                for (int k = 0; k < 4; k++)
                    if (i != j && links[i][k] == j)
                        best[i][j] = apart(&g, i, j);
            }
        for (int k = 0; k < N; k++)
            for (int i = 0; i < N; i++)
                for (int j = 0; j < N; j++)
                    if (best[i][k] < FLT_MAX && best[k][j] < FLT_MAX)
                        best[i][j] = fminf(best[i][j], best[i][k] + best[k][j]);
        for (int i = 0; i < N; i++)
            for (int j = 0; j < N; j++) {
                int n = pathgrid_search(&g, i, j, path, N);
                CHECK((n > 0) == (best[i][j] < FLT_MAX));
                if (n == 0)
                    continue;
                ways++;
                CHECK(path[0] == i && path[n - 1] == j);
                float length = length_of(&g, path, n);
                longer += length > best[i][j] + 0.01f;
                CHECK(length < best[i][j] * 2.0f + 0.01f);
            }
    }
    printf("  %d ways, %d of them not the shortest\n", ways, longer);
    CHECK(longer * 20 < ways);
}

static void test_damaged(void)
{
    const int32_t points[][3] = { { 0, 0, 0 }, { 9, 9, 9 } };
    const uint16_t parts[] = { 0, 0 };
    const int links[][8] = { { 1, -1 }, { 0, -1 } };
    uint32_t size = make_grid(s_data, points, parts, 2, links);
    PathGrid g;
    CHECK(pathgrid_open(&g, s_data, size, 0, 0));
    CHECK(!pathgrid_open(&g, s_data, size - 2, 0, 0) && g.count == 0);
    CHECK(!pathgrid_open(&g, s_data, 4, 0, 0));
    uint16_t *to = (uint16_t *)(s_data + sizeof(GridHeader) + 2 * sizeof(GridPoint));
    to[1] = 2; /* a point that isn't there */
    CHECK(!pathgrid_open(&g, s_data, size, 0, 0));
    to[1] = 0;
    ((GridPoint *)(s_data + sizeof(GridHeader)))[1].links = 2; /* past the last link */
    CHECK(!pathgrid_open(&g, s_data, size, 0, 0));
    ((GridHeader *)s_data)->point_count = 0;
    CHECK(!pathgrid_open(&g, s_data, size, 0, 0));
}

int main(void)
{
    test_ways();
    test_shortest();
    test_damaged();
    printf(s_failures ? "test_pathgrid: %d checks failed\n" : "test_pathgrid: ok\n", s_failures);
    return s_failures != 0;
}

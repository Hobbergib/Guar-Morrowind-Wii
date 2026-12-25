/* A port of OpenMW's apps/openmw/mwmechanics/pathgrid.cpp (with
 * components/misc/pathgridutils.hpp and pathfinding.cpp's
 * getClosestReachablePoint). Costs, their order and how they round are its
 * own, as they decide which of two ways an actor takes. */
#include <float.h>
#include <stddef.h>
#include <string.h>

#include "ai/pathgrid.h"

_Static_assert(sizeof(GridHeader) == 8, "a path grid's header is 8 bytes");
_Static_assert(sizeof(GridPoint) == 20, "a path grid's point is 20 bytes");

#define NONE 0xFFFF

/* The search's scores and lists: one search at a time (the main loop's). */
static float s_so_far[PATHGRID_MAX_POINTS], s_expected[PATHGRID_MAX_POINTS];
static uint16_t s_parent[PATHGRID_MAX_POINTS], s_next[PATHGRID_MAX_POINTS];
static uint8_t s_state[PATHGRID_MAX_POINTS];
enum { UNSEEN, OPEN, CLOSED };

bool pathgrid_open(PathGrid *g, const uint8_t *data, uint32_t size, int32_t corner_x,
                   int32_t corner_y)
{
    memset(g, 0, sizeof *g);
    const GridHeader *h = (const GridHeader *)data;
    if (!data || ((uintptr_t)data & 3) || size < sizeof *h || !h->point_count ||
        h->point_count > PATHGRID_MAX_POINTS)
        return false;
    uint32_t points = h->point_count * (uint32_t)sizeof(GridPoint);
    if (points > size - sizeof *h || h->link_count > (size - sizeof *h - points) / 2)
        return false;
    const GridPoint *p = (const GridPoint *)(data + sizeof *h);
    const uint16_t *links = (const uint16_t *)(data + sizeof *h + points);
    for (int i = 0; i < h->point_count; i++)
        if ((uint32_t)p[i].first + p[i].links > h->link_count)
            return false;
    for (uint32_t i = 0; i < h->link_count; i++)
        if (links[i] >= h->point_count)
            return false;
    g->points = p;
    g->links = links;
    g->count = h->point_count;
    g->corner[0] = corner_x;
    g->corner[1] = corner_y;
    return true;
}

V3 pathgrid_point(const PathGrid *g, int i)
{
    const int32_t *p = g->points[i].pos;
    return (V3){ (float)(p[0] + g->corner[0]), (float)(p[1] + g->corner[1]), (float)p[2] };
}

/* CoordinateConverter::toLocalVec3. */
static V3 to_local(const PathGrid *g, V3 place)
{
    return (V3){ place.x - (float)g->corner[0], place.y - (float)g->corner[1], place.z };
}

/* Misc::distanceSquared, in the cell's own coordinates. */
static float distance2(const PathGrid *g, int i, V3 at)
{
    const int32_t *p = g->points[i].pos;
    float x = (float)p[0] - at.x, y = (float)p[1] - at.y, z = (float)p[2] - at.z;
    return x * x + y * y + z * z;
}

int pathgrid_closest(const PathGrid *g, V3 place)
{
    V3 at = to_local(g, place);
    int best = 0;
    float least = distance2(g, 0, at);
    for (int i = 1; i < g->count; i++) {
        float d = distance2(g, i, at);
        if (least > d) {
            least = d;
            best = i;
        }
    }
    return best;
}

int pathgrid_closest_reachable(const PathGrid *g, V3 place, int start, bool *closest)
{
    V3 at = to_local(g, place);
    float least = FLT_MAX, least_reachable = FLT_MAX;
    int any = 0, reachable = 0;
    for (int i = 0; i < g->count; i++) {
        float d = distance2(g, i, at);
        if (d >= least_reachable)
            continue;
        if (g->points[i].part == g->points[start].part) {
            least_reachable = d;
            reachable = i;
        }
        if (d < least) {
            least = d;
            any = i;
        }
    }
    *closest = reachable == any;
    return reachable;
}

/* costAStar: 300 times the distance along the axes. */
static float cost(const PathGrid *g, int a, int b)
{
    const int32_t *p = g->points[a].pos, *q = g->points[b].pos;
    int32_t sum = 0;
    for (int k = 0; k < 3; k++)
        sum += p[k] > q[k] ? p[k] - q[k] : q[k] - p[k];
    return 300.0f * (float)sum;
}

int pathgrid_search(const PathGrid *g, int start, int goal, uint16_t *path, int max)
{
    if (g->points[start].part != g->points[goal].part)
        return 0;
    memset(s_state, UNSEEN, (size_t)g->count);
    for (int i = 0; i < g->count; i++)
        s_parent[i] = NONE;
    s_so_far[start] = 0.0f;
    s_expected[start] = cost(g, start, goal);
    s_next[start] = NONE;
    s_state[start] = OPEN;
    uint16_t open = (uint16_t)start; /* a list, the least expected first */
    int current = start;
    while (open != NONE) {
        current = open;
        open = s_next[current];
        if (current == goal)
            break;
        s_state[current] = CLOSED;
        const GridPoint *from = &g->points[current];
        for (int k = 0; k < from->links; k++) {
            int to = g->links[from->first + k];
            if (s_state[to] == CLOSED)
                continue;
            float so_far = s_so_far[current] + cost(g, current, to);
            if (s_state[to] == OPEN && !(so_far < s_so_far[to]))
                continue;
            s_parent[to] = (uint16_t)current;
            s_so_far[to] = so_far;
            s_expected[to] = so_far + cost(g, to, goal);
            if (s_state[to] == OPEN)
                continue; /* a better way to it leaves its place in the list */
            s_state[to] = OPEN;
            uint16_t *at = &open;
            while (*at != NONE && !(s_expected[*at] > s_expected[to]))
                at = &s_next[*at];
            s_next[to] = *at;
            *at = (uint16_t)to;
        }
    }
    if (current != goal)
        return 0;
    int count = 1;
    for (int i = goal; s_parent[i] != NONE; i = s_parent[i])
        count++;
    int at = count - 1;
    for (int i = goal; at >= 0; i = s_parent[i], at--)
        if (at < max)
            path[at] = (uint16_t)i;
    return count;
}

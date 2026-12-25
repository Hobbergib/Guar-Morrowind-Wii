#include <float.h>
#include <math.h>

#include "physics/ray.h"
#include "scene/actorworld.h"
#include "scene/cell.h"
#include "scene/cellview.h"
#include "scene/gcl.h"
#include "scene/player.h"
#include "scene/terrain.h"

#define LAND_PIECE 256.0f /* a line over the land is looked at in pieces this long */
#define LAND_TRIS  56     /* what a piece's box can hold: at most 4 x 4 squares, and some */
#define BELOW      1000.0f

static PhysTri s_land[LAND_TRIS];
static f32 s_swim_height = 0.9f; /* fSwimHeightScale; the pack's is read at start-up */

/* How far along a line the land is, or max. */
static f32 land_nearest(const Terrain *t, const f32 from[3], const f32 dir[3], f32 max)
{
    V3 ray = { dir[0], dir[1], dir[2] };
    for (f32 at = 0.0f; at < max; at += LAND_PIECE) {
        f32 end = fminf(at + LAND_PIECE, max), lo[3], hi[3];
        for (int k = 0; k < 3; k++) {
            f32 a = from[k] + dir[k] * at, b = from[k] + dir[k] * end;
            lo[k] = fminf(a, b) - 1.0f;
            hi[k] = fmaxf(a, b) + 1.0f;
        }
        int n = terrain_collect_ray(t, lo, hi, from, s_land, LAND_TRIS);
        f32 nearest = max, d;
        for (int i = 0; i < n; i++)
            if (ray_hits_triangle(ray, &s_land[i], &d) && d < nearest)
                nearest = d;
        if (nearest < max)
            return nearest;
    }
    return max;
}

/* The first thing a line meets, or max: placed objects, doors and the land
 * as ray says. */
static f32 nearest_hit(const f32 from[3], const f32 dir[3], f32 max, bool doors, bool land)
{
    for (int i = 0; i < cellslots_count(); i++) {
        const CellSlot *s = cellslots_slot(i);
        if (s->state != SLOT_SHOWN)
            continue;
        if (s->cell_ok)
            max = cell_nearest(&s->cell, from, dir, max, doors);
        if (land && s->terrain_ok)
            max = land_nearest(&s->terrain, from, dir, max);
    }
    return max;
}

/* Whether a line meets a box (its middle and half its size). */
static bool line_meets_box(V3 from, V3 to, const f32 center[3], const f32 half[3])
{
    const f32 a[3] = { from.x, from.y, from.z }, b[3] = { to.x, to.y, to.z };
    f32 enter = 0.0f, leave = 1.0f;
    for (int k = 0; k < 3; k++) {
        f32 lo = center[k] - half[k] - a[k], hi = center[k] + half[k] - a[k], d = b[k] - a[k];
        if (fabsf(d) < 1e-6f) {
            if (lo > 0.0f || hi < 0.0f)
                return false;
            continue;
        }
        f32 t0 = lo / d, t1 = hi / d;
        enter = fmaxf(enter, fminf(t0, t1));
        leave = fminf(leave, fmaxf(t0, t1));
    }
    return enter <= leave;
}

/* Calls test for the box of every other actor, and the player's, until one
 * says true. */
static bool any_actor(const ActorWorld *w,
                      bool (*test)(const f32 center[3], const f32 half[3], const void *ctx),
                      const void *ctx)
{
    for (int k = 0; k < cellslots_count(); k++) {
        const CellSlot *s = cellslots_slot(k);
        if (s->state != SLOT_SHOWN || !s->cell_ok)
            continue;
        const Cell *c = &s->cell;
        for (u32 i = 0; i < c->actor_count; i++) {
            const GclActor *a = &c->actors[i];
            if ((s == w->slot && (int)i == w->self) || c->ref_hidden[a->ref] ||
                (a->flags & GCL_ACTOR_DEAD) || a->half[0] <= 0.0f)
                continue;
            const f32(*m)[4] = c->refs[a->ref].matrix;
            f32 half[3], center[3];
            cell_actor_box(a, atan2f(m[0][1], m[0][0]), half, center);
            for (int j = 0; j < 3; j++)
                center[j] += m[j][3];
            if (test(center, half, ctx))
                return true;
        }
    }
    guVector at, size;
    player_box(&at, &size);
    f32 center[3] = { at.x, at.y, at.z }, half[3] = { size.x, size.y, size.z };
    return test(center, half, ctx);
}

typedef struct Line {
    V3 from, to;
} Line;

static bool on_line(const f32 center[3], const f32 half[3], const void *ctx)
{
    const Line *l = ctx;
    return line_meets_box(l->from, l->to, center, half);
}

static bool blocked(void *ctx, V3 from, V3 to, AiRay ray)
{
    f32 a[3] = { from.x, from.y, from.z };
    f32 d[3] = { to.x - from.x, to.y - from.y, to.z - from.z };
    f32 length = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (length < 1e-3f)
        return false;
    for (int k = 0; k < 3; k++)
        d[k] /= length;
    bool all = ray == AI_RAY_ALL;
    Line line = { from, to };
    return (all && any_actor(ctx, on_line, &line)) ||
           nearest_hit(a, d, length, ray != AI_RAY_THINGS, all) < length;
}

typedef struct Ball {
    V3 at;
    f32 radius;
} Ball;

/* testAabbAgainstSphere. */
static bool in_ball(const f32 center[3], const f32 half[3], const void *ctx)
{
    const Ball *b = ctx;
    const f32 at[3] = { b->at.x, b->at.y, b->at.z };
    f32 d2 = 0.0f;
    for (int k = 0; k < 3; k++) {
        f32 off = fabsf(at[k] - center[k]) - half[k];
        d2 += off > 0.0f ? off * off : 0.0f;
    }
    return d2 < b->radius * b->radius;
}

static bool occupied(void *ctx, V3 place, f32 radius)
{
    Ball ball = { place, radius };
    return any_actor(ctx, in_ball, &ball);
}

/* Its own cell's doors that are shut and still (getNearbyDoor): where the
 * cell file turned them. */
static bool door_near(void *ctx, V3 at, f32 yaw, f32 distance)
{
    const ActorWorld *w = ctx;
    const Cell *c = &w->slot->cell;
    for (u32 i = 0; i < c->door_count; i++) {
        u32 r = c->doors[i].ref;
        const f32(*m)[4] = c->refs[r].matrix, (*placed)[4] = c->file_refs[r].matrix;
        if (c->ref_hidden[r] || m[0][0] != placed[0][0] || m[0][1] != placed[0][1])
            continue;
        if (ai_faces_door(at, yaw, (V3){ m[0][3], m[1][3], m[2][3] }, distance))
            return true;
    }
    return false;
}

static bool near_edge(void *ctx, V3 at)
{
    const ActorWorld *w = ctx;
    int x, y;
    return !w->slot->interior && cellview_center(&x, &y) && ai_near_edge(at, x, y);
}

static bool wet(void *ctx, V3 place)
{
    const ActorWorld *w = ctx;
    if (!w->slot->cell.has_water)
        return false;
    const f32 from[3] = { place.x, place.y, place.z }, down[3] = { 0.0f, 0.0f, -1.0f };
    f32 d = nearest_hit(from, down, BELOW, true, true);
    return ai_over_water(place.z, d < BELOW ? place.z - d : -FLT_MAX, w->slot->cell.water);
}

void actorworld_answer(AiWorld *world, ActorWorld *ctx)
{
    world->ctx = ctx;
    world->grid = ctx->slot->cell.has_grid ? &ctx->slot->cell.grid : NULL;
    world->blocked = blocked;
    world->door = door_near;
    world->edge = near_edge;
    world->occupied = occupied;
    world->wet = wet;
}

void actorworld_set_swim_height(f32 scale)
{
    s_swim_height = scale;
}

f32 actorworld_half_height(const Cell *c, const GclActor *a, f32 scale)
{
    const f32 own = a->scale, by = own != 0.0f ? scale / own : 1.0f;
    const f32(*m)[4] = c->file_refs[a->ref].matrix;
    f32 tall = 1.0f; /* its race's height: what its matrix has over its scale */
    if ((a->flags & GCL_ACTOR_NPC) && own != 0.0f)
        tall = sqrtf(m[0][2] * m[0][2] + m[1][2] * m[1][2] + m[2][2] * m[2][2]) / fabsf(own);
    return a->half[2] * by * tall;
}

bool actorworld_swims(const Cell *c, f32 z, f32 half_height)
{
    return c->has_water && z + s_swim_height * 2.0f * half_height < c->water;
}

void actorworld_water(const Cell *c, f32 half_height, Mover *body)
{
    mover_water(body, c->has_water ? c->water : MOVER_DRY, half_height, s_swim_height);
}

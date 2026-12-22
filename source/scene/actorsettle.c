#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <ogc/lwp_watchdog.h>

#include "core/log.h"
#include "physics/mover.h"
#include "scene/actorsettle.h"
#include "scene/cell.h"
#include "scene/gcl.h"
#include "scene/groundray.h"
#include "scene/terrain.h"
#include "world/cellslots.h"
#include "world/worldsave.h"
#include "world/worldstate.h"

#define CELL_SIZE    8192.0f
#define SETTLE_LIFT  20.0f   /* World::adjustPosition: "place slightly above terrain" */
#define SETTLE_DEPTH 8192.0f /* ... and trace down a cell's size */
#define GATHER_SLACK 32.0f
#define MAX_TRIS     1024
#define MAX_RAY_TRIS 128 /* what the line down through its position meets */
/* Each settle gathers and sweeps a column a cell deep, and arriving outside
 * brings every creature in nine cells into range at once (18 ms of it in
 * one frame at the start, in Dolphin): a frame settles the nearest until it
 * has spent this, at least one. */
#define SETTLE_BUDGET_US 2000
#define MAX_WAITING      64

static PhysTri s_tris[MAX_TRIS];
static PhysTri s_ray[MAX_RAY_TRIS];
static u32 s_settled;
static bool s_full_warned;

u32 actorsettle_count(void)
{
    return s_settled;
}

/* The slot an exterior point is in, shown with its objects' models all in. */
static const CellSlot *ground_slot(f32 x, f32 y)
{
    CellSlot *s = cellslots_find_exterior((int)floorf(x / CELL_SIZE), (int)floorf(y / CELL_SIZE));
    if (!s || s->state != SLOT_SHOWN || !s->cell_ok || !cell_assets_complete(&s->cell))
        return NULL;
    return s;
}

/* Every shown cell's collision triangles (land and objects) in lo..hi,
 * relative to origin. */
static int gather(const f32 lo[3], const f32 hi[3], const f32 origin[3])
{
    int count = 0;
    for (int i = 0; i < cellslots_count() && count < MAX_TRIS; i++) {
        const CellSlot *s = cellslots_slot(i);
        if (s->state != SLOT_SHOWN)
            continue;
        if (s->terrain_ok)
            count += terrain_collect_collision(&s->terrain, lo, hi, origin, s_tris + count,
                                               MAX_TRIS - count);
        if (s->cell_ok)
            count +=
                cell_collect_collision(&s->cell, lo, hi, origin, s_tris + count, MAX_TRIS - count);
    }
    if (count >= MAX_TRIS && !s_full_warned) {
        s_full_warned = true;
        log_warn("actors",
                 "more than %d collision triangles under a creature at %.0f %.0f: "
                 "left where it is",
                 MAX_TRIS, origin[0], origin[1]);
    }
    return count;
}

/* Whether every exterior cell whose objects could reach lo..hi (the cells
 * round it) is shown with its models all in: one still loading has no
 * triangles yet, and a creature on its bridge or rock would fall through. */
static bool neighbours_ready(const f32 lo[3], const f32 hi[3])
{
    int x0 = (int)floorf(lo[0] / CELL_SIZE) - 1, x1 = (int)floorf(hi[0] / CELL_SIZE) + 1;
    int y0 = (int)floorf(lo[1] / CELL_SIZE) - 1, y1 = (int)floorf(hi[1] / CELL_SIZE) + 1;
    for (int x = x0; x <= x1; x++) {
        for (int y = y0; y <= y1; y++) {
            const CellSlot *s = cellslots_find_exterior(x, y);
            if (!s)
                continue; /* not loaded: nothing of it in the scene */
            if (s->state != SLOT_SHOWN)
                return false;
            if (!s->cell_ok || cell_assets_complete(&s->cell))
                continue;
            f32 reach = s->cell.max_radius + GATHER_SLACK;
            if (hi[0] < x * CELL_SIZE - reach || lo[0] > (x + 1) * CELL_SIZE + reach ||
                hi[1] < y * CELL_SIZE - reach || lo[1] > (y + 1) * CELL_SIZE + reach)
                continue; /* its objects can't reach the creature */
            return false;
        }
    }
    return true;
}

/* World::adjustPosition for one creature of own's cell, from where it is
 * now; ground: the cell it stands in (its own, or a neighbour outside).
 * False to try again later: a cell round it is still loading. */
static bool settle(const CellSlot *own, const CellSlot *ground, const GclActor *a,
                   WorldPlacement *p)
{
    /* Only the traced are moved. OpenMW lifts fliers, swimmers and actors
     * without a box 20 too, each time their cell loads, then its physics
     * and AI move them; Guar has neither yet, so the lift would pile up a
     * visit at a time (docs/status.md). */
    if (!(a->flags & GCL_ACTOR_SETTLES))
        return true;
    f32 z = p->pos[2];
    f32 land;
    if (!ground->interior && ground->terrain_ok &&
        terrain_height(&ground->terrain, p->pos[0], p->pos[1], &land))
        z = fmaxf(z, land);
    z += SETTLE_LIFT;
    V3 half = { a->half[0], a->half[1], a->half[2] };
    V3 offset = { a->offset[0], a->offset[1], a->offset[2] };
    f32 origin[3] = { p->pos[0], p->pos[1], z };
    f32 lo[3], hi[3];
    for (int k = 0; k < 3; k++) {
        lo[k] = origin[k] + a->offset[k] - a->half[k] - GATHER_SLACK;
        hi[k] = origin[k] + a->offset[k] + a->half[k] + GATHER_SLACK;
    }
    lo[2] -= SETTLE_DEPTH;
    if (!ground->interior && !neighbours_ready(lo, hi))
        return false;
    int count = gather(lo, hi, origin);
    if (count >= MAX_TRIS)
        return true; /* some left out: the floor might be one, so it stays put */
    int rays = groundray_collect(origin[0], origin[1], origin[2], origin[2] - SETTLE_DEPTH, origin,
                                 s_ray, MAX_RAY_TRIS);
    V3 landed;
    bool on_slope;
    V3 here = { 0.0f, 0.0f, 0.0f };
    if (!mover_trace_down_box(half, offset, here, SETTLE_DEPTH, s_tris, count, s_ray, rays, &landed,
                              &on_slope))
        return true; /* nothing below: left where it is (not lifted again each visit) */
    z = fminf(z, z + landed.z);
    if (z == p->pos[2])
        return true;
    WorldRef ref;
    f32 center[3], radius;
    if (!cell_ref_info(&own->cell, a->ref, &ref, center, &radius))
        return true;
    p->pos[2] = z;
    worldsave_check(worldstate_move(ref, p), "put a creature on the ground");
    return true;
}

/* A creature in range waiting to be put on the ground. */
typedef struct Waiting {
    u16 slot;
    u16 actor;
    f32 distance2;
} Waiting;

static int nearer(const void *a, const void *b)
{
    f32 da = ((const Waiting *)a)->distance2, db = ((const Waiting *)b)->distance2;
    return (da > db) - (da < db);
}

void actorsettle_update(const guVector *player)
{
    Waiting waiting[MAX_WAITING];
    int count = 0;
    for (int i = 0; i < cellslots_count(); i++) {
        const CellSlot *s = cellslots_slot(i);
        const Cell *c = &s->cell;
        if (s->state != SLOT_SHOWN || !s->cell_ok || !c->actor_count)
            continue;
        if (s->interior && !cell_assets_complete(c))
            continue;
        for (u32 n = 0; n < c->actor_count; n++) {
            const GclActor *a = &c->actors[n];
            if (c->actor_settled[n] || c->ref_hidden[a->ref])
                continue; /* done, or not in the scene (disabled, moved away) */
            WorldPlacement p;
            cell_ref_placement(c, a->ref, &p);
            f32 dx = p.pos[0] - player->x, dy = p.pos[1] - player->y, dz = p.pos[2] - player->z;
            f32 d2 = dx * dx + dy * dy + dz * dz;
            if (d2 > ACTORSETTLE_RANGE * ACTORSETTLE_RANGE)
                continue;
            if (!(a->flags & GCL_ACTOR_SETTLES)) { /* not moved (settle()): done at once */
                c->actor_settled[n] = 1;
                s_settled++;
                continue;
            }
            if (count < MAX_WAITING) /* the rest wait for a later frame */
                waiting[count++] = (Waiting){ (u16)i, (u16)n, d2 };
        }
    }
    /* The nearest first, until this frame's share is spent (Wii: OpenMW
     * settles them all in the frame they come within range). */
    qsort(waiting, (size_t)count, sizeof waiting[0], nearer);
    u64 start = gettime();
    for (int k = 0; k < count; k++) {
        if (k > 0 && ticks_to_microsecs(gettime() - start) >= SETTLE_BUDGET_US)
            break;
        const CellSlot *s = cellslots_slot(waiting[k].slot);
        const Cell *c = &s->cell;
        const GclActor *a = &c->actors[waiting[k].actor];
        WorldPlacement p;
        cell_ref_placement(c, a->ref, &p);
        const CellSlot *ground = s->interior ? s : ground_slot(p.pos[0], p.pos[1]);
        if (!ground)
            continue; /* what it stands on is still loading */
        if (!settle(s, ground, a, &p))
            continue; /* a cell round it is still loading */
        c->actor_settled[waiting[k].actor] = 1;
        s_settled++;
    }
}

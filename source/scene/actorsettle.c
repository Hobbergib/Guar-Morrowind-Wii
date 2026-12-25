#include <math.h>
#include <string.h>

#include <ogc/lwp_watchdog.h>

#include "core/log.h"
#include "physics/mover.h"
#include "scene/actorsettle.h"
#include "scene/actorworld.h"
#include "scene/cell.h"
#include "scene/cellview.h"
#include "scene/gcl.h"
#include "scene/groundray.h"
#include "scene/nearby.h"
#include "scene/nearest.h"
#include "scene/terrain.h"
#include "world/cellslots.h"
#include "world/worldsave.h"
#include "world/worldstate.h"

#define CELL_SIZE    8192.0f
#define SETTLE_LIFT  20.0f   /* World::adjustPosition: "place slightly above terrain" */
#define SETTLE_DEPTH 8192.0f /* ... and trace down a cell's size */
#define GATHER_SLACK 32.0f
#define MAX_TRIS     NEARBY_BUFFER
#define MAX_RAY_TRIS 128 /* what the line down through its position meets */
/* Each settle gathers and sweeps a column a cell deep, and cells coming in
 * bring every creature in them into range at once: a frame of play settles
 * the nearest until it has spent this, at least one. */
#define SETTLE_BUDGET_US 2000
#define MAX_WAITING      64

static PhysShape s_shapes[NEARBY_SHAPES];
static PhysTri s_ray[MAX_RAY_TRIS];
static u32 s_settled;
static bool s_full_warned;

u32 actorsettle_count(void)
{
    return s_settled;
}

/* The slot of the cell an actor of own's stands in, shown with its objects'
 * models all in: own itself in an interior, or outside where there's nothing
 * but sea. NULL: not yet. */
static const CellSlot *ground_slot(const CellSlot *own, f32 x, f32 y)
{
    if (own->interior)
        return own;
    const int cx = (int)floorf(x / CELL_SIZE), cy = (int)floorf(y / CELL_SIZE);
    if (!cellview_shows_exterior(cx, cy))
        return NULL;
    const CellSlot *s = cellslots_find_exterior(cx, cy);
    if (!s)
        return own;
    return !s->cell_ok || cell_assets_complete(&s->cell) ? s : NULL; /* or only land */
}

/* The collision triangles (land and objects) in lo..hi, relative to
 * origin. */
static void gather(const f32 lo[3], const f32 hi[3], V3 origin, PhysTris *out)
{
    nearby_triangles(lo, hi, origin, nearby_buffer(), MAX_TRIS, s_shapes, out);
    if (out->count >= MAX_TRIS && !s_full_warned) {
        s_full_warned = true;
        log_warn("actors",
                 "more than %d collision triangles under a creature at %.0f %.0f: "
                 "left where it is",
                 MAX_TRIS, origin.x, origin.y);
    }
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

/* Whether World::adjustPosition puts it on what's below: not if it flies
 * (one without a box counts as if it does), or swims where it is now. The
 * dead don't move: the converter says. */
static bool comes_down(const Cell *c, const GclActor *a, const WorldPlacement *p)
{
    if (a->flags & GCL_ACTOR_DEAD)
        return (a->flags & GCL_ACTOR_SETTLES) != 0;
    return !(a->flags & GCL_ACTOR_FLIES) && a->half[2] > 0.0f &&
           !actorworld_swims(c, p->pos[2], actorworld_half_height(c, a, p->scale));
}

typedef enum Fall {
    FALL_LATER, /* a cell round it is still loading */
    FALL_NONE,  /* nothing below, or too much to be sure of its floor */
    FALL_LANDED,
} Fall;

/* Its box down from z, then the line through its position: *land. */
static Fall fall(const CellSlot *ground, const GclActor *a, const WorldPlacement *p, f32 z,
                 f32 *land)
{
    f32 h[3], o[3];
    cell_actor_box(a, p->rot[2], h, o);
    V3 half = { h[0], h[1], h[2] }, offset = { o[0], o[1], o[2] };
    f32 origin[3] = { p->pos[0], p->pos[1], z };
    f32 lo[3], hi[3];
    for (int k = 0; k < 3; k++) {
        lo[k] = origin[k] + o[k] - h[k] - GATHER_SLACK;
        hi[k] = origin[k] + o[k] + h[k] + GATHER_SLACK;
    }
    lo[2] -= SETTLE_DEPTH;
    if (!ground->interior && !neighbours_ready(lo, hi))
        return FALL_LATER;
    V3 here = { origin[0], origin[1], origin[2] };
    PhysWorld below = { .actor_count = 0 };
    gather(lo, hi, here, &below.tris);
    if (below.tris.count >= MAX_TRIS)
        return FALL_NONE; /* some left out: the floor might be one */
    int rays = groundray_collect(origin[0], origin[1], origin[2], origin[2] - SETTLE_DEPTH, origin,
                                 s_ray, MAX_RAY_TRIS);
    const PhysTri *line = rays < 0 ? nearby_buffer() : s_ray; /* too many: the box's */
    if (rays < 0)
        rays = below.tris.count;
    V3 landed;
    bool on_slope;
    if (!mover_trace_down_box(half, offset, here, SETTLE_DEPTH, &below, line, rays, &landed,
                              &on_slope))
        return FALL_NONE;
    *land = landed.z;
    return FALL_LANDED;
}

/* World::adjustPosition for one actor of own's cell, from where it is now;
 * ground: the cell it stands in (its own, or a neighbour outside). False to
 * try again later: a cell round it is still loading. */
static bool settle(const CellSlot *own, const CellSlot *ground, const GclActor *a,
                   WorldPlacement *p)
{
    f32 z = p->pos[2], land;
    if (!ground->interior && ground->terrain_ok &&
        terrain_height(&ground->terrain, p->pos[0], p->pos[1], &land))
        z = fmaxf(z, land);
    z += SETTLE_LIFT;
    if (comes_down(&own->cell, a, p)) {
        Fall f = fall(ground, a, p, z, &land);
        if (f == FALL_LATER)
            return false;
        if (f == FALL_NONE)
            return true; /* left where it is (not lifted again each visit) */
        z = fminf(z, land);
    } /* else it hangs there: its own movement takes it on */
    if (z == p->pos[2])
        return true;
    p->pos[2] = z;
    WorldRef ref = { own->cell.ref_ids[a->ref].number, own->cell.ref_ids[a->ref].file };
    worldsave_check(worldstate_move(ref, p), "put a creature on the ground");
    return true;
}

/* Settles the nearest in range, until budget_us is spent (0: all it
 * found), at most MAX_WAITING of them. Returns how many. */
static int settle_nearest(const guVector *player, u32 budget_us)
{
    Nearest waiting[MAX_WAITING];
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
            count = nearest_offer(waiting, count, MAX_WAITING, (Nearest){ (u16)i, (u16)n, d2 });
        }
    }
    nearest_sort(waiting, count);
    int settled = 0;
    u64 start = gettime();
    for (int k = 0; k < count; k++) {
        if (budget_us && k > 0 && ticks_to_microsecs(gettime() - start) >= budget_us)
            break;
        const CellSlot *s = cellslots_slot(waiting[k].slot);
        const Cell *c = &s->cell;
        const GclActor *a = &c->actors[waiting[k].index];
        WorldPlacement p;
        cell_ref_placement(c, a->ref, &p);
        const CellSlot *ground = ground_slot(s, p.pos[0], p.pos[1]);
        if (!ground)
            continue; /* what it stands on is still loading */
        if (!settle(s, ground, a, &p))
            continue; /* a cell round it is still loading */
        c->actor_settled[waiting[k].index] = 1;
        s_settled++;
        settled++;
    }
    return settled;
}

void actorsettle_update(const guVector *player)
{
    settle_nearest(player, SETTLE_BUDGET_US);
}

void actorsettle_arrive(const guVector *player)
{
    while (settle_nearest(player, 0) == MAX_WAITING)
        ; /* a full list: there may be more */
}

#include <math.h>
#include <string.h>

#include "core/log.h"
#include "physics/mover.h"
#include "scene/actorsettle.h"
#include "scene/cell.h"
#include "scene/gcl.h"
#include "scene/terrain.h"
#include "world/cellslots.h"
#include "world/worldsave.h"
#include "world/worldstate.h"

#define CELL_SIZE    8192.0f
#define SETTLE_LIFT  20.0f   /* World::adjustPosition: "place slightly above terrain" */
#define SETTLE_DEPTH 8192.0f /* ... and trace down a cell's size */
#define GATHER_SLACK 32.0f
#define MAX_TRIS     1024

static PhysTri s_tris[MAX_TRIS];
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
                 "some left out",
                 MAX_TRIS, origin[0], origin[1]);
    }
    return count;
}

/* World::adjustPosition for one creature of own's cell, from where it is
 * now; ground: the cell it stands in (its own, or a neighbour outside). */
static void settle(const CellSlot *own, const CellSlot *ground, const GclActor *a,
                   WorldPlacement *p)
{
    f32 z = p->pos[2];
    f32 land;
    if (!ground->interior && ground->terrain_ok &&
        terrain_height(&ground->terrain, p->pos[0], p->pos[1], &land))
        z = fmaxf(z, land);
    z += SETTLE_LIFT;
    if (a->flags & GCL_ACTOR_SETTLES) {
        V3 half = { a->half[0], a->half[1], a->half[2] };
        V3 offset = { a->offset[0], a->offset[1], a->offset[2] };
        f32 origin[3] = { p->pos[0], p->pos[1], z };
        f32 lo[3], hi[3];
        for (int k = 0; k < 3; k++) {
            lo[k] = origin[k] + a->offset[k] - a->half[k] - GATHER_SLACK;
            hi[k] = origin[k] + a->offset[k] + a->half[k] + GATHER_SLACK;
        }
        lo[2] -= SETTLE_DEPTH;
        int count = gather(lo, hi, origin);
        V3 landed;
        bool on_slope;
        V3 here = { 0.0f, 0.0f, 0.0f };
        if (mover_trace_down_box(half, offset, here, SETTLE_DEPTH, s_tris, count, &landed,
                                 &on_slope))
            z = fminf(z, z + landed.z);
    }
    if (z == p->pos[2])
        return;
    WorldRef ref;
    f32 center[3], radius;
    if (!cell_ref_info(&own->cell, a->ref, &ref, center, &radius))
        return;
    p->pos[2] = z;
    worldsave_check(worldstate_move(ref, p), "put a creature on the ground");
}

void actorsettle_update(const guVector *player)
{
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
            if (dx * dx + dy * dy + dz * dz > ACTORSETTLE_RANGE * ACTORSETTLE_RANGE)
                continue;
            const CellSlot *ground = s->interior ? s : ground_slot(p.pos[0], p.pos[1]);
            if (!ground)
                continue; /* what it stands on is still loading */
            settle(s, ground, a, &p);
            c->actor_settled[n] = 1;
            s_settled++;
        }
    }
}

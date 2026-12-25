#include <math.h>

#include <ogc/lwp_watchdog.h>

#include "core/log.h"
#include "scene/actorwalk.h"
#include "scene/cell.h"
#include "scene/gcl.h"
#include "scene/nearby.h"
#include "scene/player.h"

#define MAX_ACTORS   64
#define GATHER_SLACK 16.0f /* units round the body's reach: what it's pushed out by, and some */

static PhysShape s_shapes[NEARBY_SHAPES];
static PhysBox s_actors[MAX_ACTORS];
static ActorWalkCost s_cost;
static bool s_full_warned;

const ActorWalkCost *actorwalk_cost(void)
{
    return &s_cost;
}

/* How a body turned by yaw (its sine and cosine) sees something in the
 * world: sideways and ahead of it. back: the other way round. */
static V3 seen(V3 v, f32 s, f32 c, bool back)
{
    if (back)
        s = -s;
    return (V3){ c * v.x - s * v.y, s * v.x + c * v.y, v.z };
}

static V3 sub(V3 a, V3 b)
{
    return (V3){ a.x - b.x, a.y - b.y, a.z - b.z };
}

static V3 add(V3 a, V3 b)
{
    return (V3){ a.x + b.x, a.y + b.y, a.z + b.z };
}

/* The other actors reaching into lo..hi, and the player. */
static int gather_actors(const CellSlot *slot, int self, const f32 lo[3], const f32 hi[3],
                         const f32 origin[3], f32 yaw, bool player)
{
    int n = 0;
    for (int k = 0; k < cellslots_count(); k++) {
        const CellSlot *s = cellslots_slot(k);
        if (s->state == SLOT_SHOWN && s->cell_ok)
            n += cell_collect_actors(&s->cell, lo, hi, origin, yaw, s == slot ? self : -1,
                                     s_actors + n, MAX_ACTORS - n);
    }
    guVector center, half;
    player_box(&center, &half);
    if (!player || n == MAX_ACTORS || center.x + half.x < lo[0] || center.x - half.x > hi[0] ||
        center.y + half.y < lo[1] || center.y - half.y > hi[1] || center.z + half.z < lo[2] ||
        center.z - half.z > hi[2])
        return n;
    V3 at = { center.x - origin[0], center.y - origin[1], center.z - origin[2] };
    V3 h = { half.x, half.y, half.z };
    if (yaw != 0.0f) {
        f32 s = sinf(yaw), c = cosf(yaw);
        at = seen(at, s, c, false);
        h.x = fabsf(c) * half.x + fabsf(s) * half.y;
        h.y = fabsf(s) * half.x + fabsf(c) * half.y;
    }
    s_actors[n++] = (PhysBox){ at, h };
    return n;
}

/* The step, among what's been gathered round it. */
static void move(Mover *m, PhysWorld *world, PhysTri *tris, bool turns, f32 yaw, V3 level,
                 V3 steered, f32 dt)
{
    if (!turns) {
        mover_unstuck(m, steered, world); /* PreStep */
        mover_move(m, level, steered, dt, world);
        return;
    }
    const V3 feet = m->feet;
    const f32 s = sinf(yaw), c = cosf(yaw);
    for (int t = 0; t < world->tris.count; t++)
        for (int k = 0; k < 3; k++)
            tris[t].v[k] = seen(tris[t].v[k], s, c, false);
    for (int k = 0; k < world->tris.shape_count; k++)
        s_shapes[k].center = add(feet, seen(sub(s_shapes[k].center, feet), s, c, false));
    m->inertia = seen(m->inertia, s, c, false);
    m->last_stuck = add(feet, seen(sub(m->last_stuck, feet), s, c, false));
    level = seen(level, s, c, false);
    steered = seen(steered, s, c, false);
    mover_unstuck(m, steered, world);
    mover_move(m, level, steered, dt, world);
    m->feet = add(feet, seen(sub(m->feet, feet), s, c, true));
    m->inertia = seen(m->inertia, s, c, true);
    m->last_stuck = add(feet, seen(sub(m->last_stuck, feet), s, c, true));
}

void actorwalk_step(Mover *m, const CellSlot *slot, int i, f32 yaw, V3 level, V3 steered, f32 dt,
                    bool player)
{
    u64 begin = gettime();
    const bool turns = (slot->cell.actors[i].flags & GCL_ACTOR_BOX_TURNS) != 0;
    const V3 feet = m->feet;
    f32 origin[3] = { feet.x, feet.y, feet.z };
    /* All it can reach: its box any way it's turned, as far as it goes and
     * steps, falls and rises. */
    f32 wide =
        turns ? sqrtf(m->half.x * m->half.x + m->half.y * m->half.y) : fmaxf(m->half.x, m->half.y);
    f32 go = (sqrtf(level.x * level.x + level.y * level.y) +
              sqrtf(m->inertia.x * m->inertia.x + m->inertia.y * m->inertia.y)) *
             dt;
    f32 fall = (fabsf(m->inertia.z) + fabsf(steered.z)) * dt + MOVER_GRAVITY * dt * dt;
    f32 reach = wide + go + MOVER_STEP_UP + GATHER_SLACK;
    f32 lo[3] = { feet.x - reach, feet.y - reach, feet.z - MOVER_STEP_DOWN - fall - GATHER_SLACK };
    f32 hi[3] = { feet.x + reach, feet.y + reach,
                  feet.z + 2.0f * m->half.z + MOVER_STEP_UP + fall + GATHER_SLACK };
    PhysTri *tris = nearby_buffer();
    PhysWorld world;
    nearby_triangles(lo, hi, feet, tris, NEARBY_BUFFER, s_shapes, &world.tris);
    s_cost.triangles = world.tris.count;
    if (world.tris.count >= NEARBY_BUFFER && !s_full_warned) {
        s_full_warned = true;
        log_warn("actors",
                 "more than %d collision triangles round an actor at %.0f %.0f: some left out",
                 NEARBY_BUFFER, feet.x, feet.y);
    }
    world.actors = s_actors;
    world.actor_count = gather_actors(slot, i, lo, hi, origin, turns ? yaw : 0.0f, player);
    u64 gathered = gettime();
    move(m, &world, tris, turns, yaw, level, steered, dt);
    s_cost.gather_us = (u32)ticks_to_microsecs(gathered - begin);
    s_cost.move_us = (u32)ticks_to_microsecs(gettime() - gathered);
}

#include <math.h>

#include "core/log.h"
#include "physics/sweep.h"
#include "scene/actors.h"
#include "scene/doors.h"
#include "scene/gcl.h"
#include "scene/player.h"
#include "world/worldstate.h"

#define MAX_MOVING 16
#define QUARTER    1.5707963f /* 90 degrees */
#define DOOR_SPEED QUARTER    /* radians a second */
#define TOUCH_TRIS 256
/* Pushing into someone by less than this doesn't stop a door. */
#define PUSH_SLACK 0.01f
#define MAX_NEAR   8 /* people at a door */

typedef struct Moving {
    CellSlot *slot;
    u32 ref;
    WorldRef id;
    bool opening;
} Moving;

static Moving s_moving[MAX_MOVING];
static int s_count;
static PhysTri s_tris[TOUCH_TRIS]; /* the door's triangles round someone, 9 KB */

static WorldRef id_of(const Cell *c, u32 ref)
{
    WorldRef w = { c->ref_ids[ref].number, c->ref_ids[ref].file };
    return w;
}

/* Whether the door is still there: its cell shown, the same object. */
static bool still_there(const Moving *m)
{
    const CellSlot *s = m->slot;
    if (s->state != SLOT_SHOWN || !s->cell_ok || m->ref >= s->cell.ref_count)
        return false;
    WorldRef w = id_of(&s->cell, m->ref);
    return w.number == m->id.number && w.file == m->id.file;
}

/* Who a door may swing into: those round it, and the player. */
static int gather(const Moving *m, bool player, ActorBox near[MAX_NEAR + 1])
{
    const GclRef *door = &m->slot->cell.refs[m->ref];
    f32 lo[3], hi[3];
    for (int k = 0; k < 3; k++) {
        lo[k] = door->center[k] - door->radius * 2.0f; /* turned, it's to its hinge's other side */
        hi[k] = door->center[k] + door->radius * 2.0f;
    }
    int n = actors_in_box(lo, hi, near, MAX_NEAR);
    if (player) {
        guVector center, half;
        player_box(&center, &half);
        near[n++] =
            (ActorBox){ { center.x, center.y, center.z }, { half.x, half.y, half.z }, NULL };
    }
    return n;
}

/* How deep the door, as placed now, is into someone's box (0: apart). */
static f32 depth_in(const CellSlot *slot, u32 ref, const ActorBox *who)
{
    f32 lo[3], hi[3];
    for (int k = 0; k < 3; k++) {
        lo[k] = who->center[k] - who->half[k] - 1.0f;
        hi[k] = who->center[k] + who->half[k] + 1.0f;
    }
    int n = cell_ref_collision(&slot->cell, ref, lo, hi, who->center, s_tris, TOUCH_TRIS);
    V3 h = { who->half[0], who->half[1], who->half[2] };
    f32 deepest = 0.0f;
    for (int i = 0; i < n; i++)
        deepest = fmaxf(deepest, box_triangle_depth(h, &s_tris[i]));
    return deepest;
}

/* Places the door at rotation z about its own axis (the rest as placed). */
static bool turn(Moving *m, const WorldPlacement *now, f32 z)
{
    WorldPlacement p = *now;
    p.rot[2] = z;
    if (worldstate_move(m->id, &p) != WS_OK) {
        log_warn("door", "the world state is full: the door stays put");
        return false;
    }
    cell_apply_world_state(&m->slot->cell, &m->slot->arena);
    return true;
}

void doors_use(CellSlot *slot, u32 ref)
{
    const Cell *c = &slot->cell;
    WorldRef id = id_of(c, ref);
    for (int i = 0; i < s_count; i++) {
        Moving *m = &s_moving[i];
        if (m->slot == slot && m->ref == ref) {
            m->opening = !m->opening; /* closing: open; opening: close */
            return;
        }
    }
    if (s_count == MAX_MOVING)
        return;
    WorldPlacement now, shut;
    cell_ref_placement(c, ref, &now);
    cell_ref_file_placement(c, ref, &shut);
    /* Shut: open it; open (or partly): close it. */
    s_moving[s_count++] = (Moving){ slot, ref, id, now.rot[2] == shut.rot[2] };
}

bool doors_moving(const CellSlot *slot, u32 ref)
{
    for (int i = 0; i < s_count; i++)
        if (s_moving[i].slot == slot && s_moving[i].ref == ref)
            return true;
    return false;
}

void doors_update(f32 dt, bool walking)
{
    for (int i = 0; i < s_count;) {
        Moving *m = &s_moving[i];
        bool keep = still_there(m);
        if (keep) {
            WorldPlacement now, shut;
            cell_ref_placement(&m->slot->cell, m->ref, &now);
            cell_ref_file_placement(&m->slot->cell, m->ref, &shut);
            f32 lo = shut.rot[2], hi = lo + QUARTER;
            f32 z = now.rot[2] + dt * DOOR_SPEED * (m->opening ? 1.0f : -1.0f);
            z = fmaxf(lo, fminf(z, hi));
            bool reached = (z == hi && m->opening) || z == lo;
            const WorldChange *was = worldstate_find(m->id);
            bool moved_before = was && (was->flags & WS_MOVED);
            ActorBox near[MAX_NEAR + 1];
            f32 before[MAX_NEAR + 1];
            int count = gather(m, walking, near);
            for (int k = 0; k < count; k++)
                before[k] = depth_in(m->slot, m->ref, &near[k]);
            keep = turn(m, &now, z);
            bool hit = false;
            for (int k = 0; keep && k < count; k++) {
                if (depth_in(m->slot, m->ref, &near[k]) <= before[k] + PUSH_SLACK)
                    continue;
                hit = true;
                if (near[k].who)
                    actors_avoid_door(near[k].who, m->slot, m->ref);
            }
            if (hit) {
                /* Into someone (deeper than it was, so a door already
                 * touching them can still turn away, as in OpenMW): back,
                 * and try again next frame. */
                if (moved_before) {
                    turn(m, &now, now.rot[2]);
                } else {
                    worldstate_unmove(m->id); /* as its cell placed it: no change to keep */
                    cell_apply_world_state(&m->slot->cell, &m->slot->arena);
                }
                reached = false;
            }
            if (keep && reached && z == lo) {
                worldstate_unmove(m->id); /* shut: as its cell placed it */
                cell_apply_world_state(&m->slot->cell, &m->slot->arena);
            }
            keep = keep && !reached;
        }
        if (keep)
            i++;
        else
            s_moving[i] = s_moving[--s_count];
    }
}

void doors_clear(void)
{
    s_count = 0;
}

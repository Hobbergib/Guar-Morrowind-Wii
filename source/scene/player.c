#include <math.h>

#include "physics/mover.h"
#include "scene/player.h"
#include "scene/terrain.h"
#include "world/cellslots.h"

#define MAX_TRIS      2048
#define CELL_SIZE     8192.0f
#define WALK_SPEED    140.0f
#define RUN_SPEED     252.0f
#define RUN_PUSH      0.75f /* the stick pushed this far runs */
#define DEAD_PUSH     0.05f
#define GATHER_SLACK  32.0f /* units round the body's reach */
#define PLAYER_HEIGHT 133.0f

static PhysTri s_tris[MAX_TRIS];
static int s_count;
static Mover s_mover;
static guVector s_feet;

void player_place(const guVector *feet)
{
    s_feet = *feet;
    V3 origin = { 0.0f, 0.0f, 0.0f };
    mover_init(&s_mover, origin);
}

/* Whether the ground under the feet has loaded: the exterior cell they're
 * in, or the interior. */
static bool ground_loaded(void)
{
    int cx = (int)floorf(s_feet.x / CELL_SIZE), cy = (int)floorf(s_feet.y / CELL_SIZE);
    for (int i = 0; i < cellslots_count(); i++) {
        const CellSlot *s = cellslots_slot(i);
        if (s->state == SLOT_SHOWN && (s->interior || (s->x == cx && s->y == cy)))
            return true;
    }
    return false;
}

/* The triangles in the box round the feet, relative to the feet. */
static void gather(f32 reach, f32 below, f32 above)
{
    f32 origin[3] = { s_feet.x, s_feet.y, s_feet.z };
    f32 lo[3] = { s_feet.x - reach, s_feet.y - reach, s_feet.z - below };
    f32 hi[3] = { s_feet.x + reach, s_feet.y + reach, s_feet.z + above };
    s_count = 0;
    for (int i = 0; i < cellslots_count() && s_count < MAX_TRIS; i++) {
        const CellSlot *s = cellslots_slot(i);
        if (s->state != SLOT_SHOWN)
            continue;
        if (s->terrain_ok)
            s_count += terrain_collect_collision(&s->terrain, lo, hi, origin, s_tris + s_count,
                                                 MAX_TRIS - s_count);
        if (s->cell_ok)
            s_count += cell_collect_collision(&s->cell, lo, hi, origin, s_tris + s_count,
                                              MAX_TRIS - s_count);
    }
}

bool player_walk(f32 forward, f32 side, f32 yaw, f32 dt, guVector *feet)
{
    *feet = s_feet;
    if (!ground_loaded())
        return false;

    f32 push = sqrtf(forward * forward + side * side);
    f32 vx = 0.0f, vy = 0.0f, speed = 0.0f;
    if (push > DEAD_PUSH) {
        speed = push > RUN_PUSH ? RUN_SPEED : WALK_SPEED;
        f32 f = forward / push, r = side / push;
        /* Forward along the yaw (0 is +Y, clockwise), right across it. */
        vx = (sinf(yaw) * f + cosf(yaw) * r) * speed;
        vy = (cosf(yaw) * f - sinf(yaw) * r) * speed;
    }

    f32 fall = fabsf(s_mover.fall) * dt + MOVER_GRAVITY * dt * dt;
    gather(s_mover.body.radii.x + speed * dt + GATHER_SLACK, MOVER_STEP_DOWN + fall + GATHER_SLACK,
           PLAYER_HEIGHT + fall + GATHER_SLACK);
    s_mover.feet.x = s_mover.feet.y = s_mover.feet.z = 0.0f;
    mover_step(&s_mover, vx, vy, dt, s_tris, s_count);
    s_feet.x += s_mover.feet.x;
    s_feet.y += s_mover.feet.y;
    s_feet.z += s_mover.feet.z;
    *feet = s_feet;
    return true;
}

int player_triangles(void)
{
    return s_count;
}

bool player_on_ground(void)
{
    return s_mover.on_ground;
}

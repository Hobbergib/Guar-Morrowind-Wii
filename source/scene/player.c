#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "core/gamedata.h"
#include "core/log.h"
#include "core/settings.h"
#include "physics/mover.h"
#include "scene/player.h"
#include "scene/terrain.h"
#include "world/cellslots.h"

#define MAX_TRIS     2048
#define CELL_SIZE    8192.0f
#define WALK_SPEED   140.0f
#define RUN_SPEED    252.0f
#define DEAD_PUSH    0.05f
#define GATHER_SLACK 32.0f /* units round the body's reach */
#define ACTORS_LIST  "pack/actors.txt"
/* Falling this long means there's nothing below (placed outside a room,
 * or through a hole in the world): give up, back where placed. */
#define FALL_LIMIT 10.0f

static PhysTri s_tris[MAX_TRIS];
static int s_count;
static Mover s_mover;
static guVector s_feet;
static guVector s_placed; /* where player_place() put the feet */
static f32 s_falling;     /* seconds since last standing */
static bool s_fell_away;
static bool s_landed;     /* logged where the player first stood after placing */
static bool s_first_step; /* logged what's near on the first step after placing */
/* OpenMW's player box (base_anim.nif's "Bounding Box"), until the pack says. */
static V3 s_half = { 29.0f, 29.0f, 66.5f };
/* OpenMW's "Always Run": no Run button is mapped on the Wii yet, so it's on
 * (OpenMW starts with it off and a Run key). */
static bool s_always_run = true;

void player_init(void)
{
    settings_add_bool("input.always_run", &s_always_run,
                      "run, rather than walk, with the stick (its push sets the speed)");
    char *list = gamedata_load_text(ACTORS_LIST, NULL);
    V3 half;
    if (list && sscanf(list, "player %f %f %f", &half.x, &half.y, &half.z) == 3 && half.x > 0.0f &&
        half.y > 0.0f && half.z > 0.0f) {
        s_half = half;
        log_info("player", "a box of half extents %.1f x %.1f x %.1f", half.x, half.y, half.z);
    } else {
        log_info("player", "no player box in the pack (build it again): %.0f x %.0f x %.0f",
                 s_half.x, s_half.y, s_half.z);
    }
    free(list);
}

void player_place(const guVector *feet)
{
    s_feet = *feet;
    s_placed = *feet;
    s_falling = 0.0f;
    s_landed = false;
    s_first_step = true;
    V3 origin = { 0.0f, 0.0f, 0.0f };
    mover_init(&s_mover, origin, s_half);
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
        /* OpenMW: run or walk by the Run switch, times how far the stick is
         * pushed (CharacterController's speed factor, at most 1). */
        speed = (s_always_run ? RUN_SPEED : WALK_SPEED) * fminf(push, 1.0f);
        f32 f = forward / push, r = side / push;
        /* Forward along the yaw (0 is +Y, clockwise), right across it. */
        vx = (sinf(yaw) * f + cosf(yaw) * r) * speed;
        vy = (cosf(yaw) * f - sinf(yaw) * r) * speed;
    }

    f32 fall = fabsf(s_mover.inertia.z) * dt + MOVER_GRAVITY * dt * dt;
    gather(fmaxf(s_half.x, s_half.y) + speed * dt + MOVER_STEP_UP + GATHER_SLACK,
           MOVER_STEP_DOWN + fall + GATHER_SLACK,
           2.0f * s_half.z + MOVER_STEP_UP + fall + GATHER_SLACK);
    if (s_first_step) {
        s_first_step = false;
        log_info("player", "placed at %.0f %.0f %.0f: %d collision triangles near", s_feet.x,
                 s_feet.y, s_feet.z, s_count);
    }
    s_mover.feet.x = s_mover.feet.y = s_mover.feet.z = 0.0f;
    mover_step(&s_mover, vx, vy, dt, s_tris, s_count);
    s_feet.x += s_mover.feet.x;
    s_feet.y += s_mover.feet.y;
    s_feet.z += s_mover.feet.z;
    s_falling = s_mover.on_ground ? 0.0f : s_falling + dt;
    if (s_mover.on_ground && !s_landed) {
        s_landed = true;
        log_info("player", "standing at %.0f %.0f %.0f (placed at %.0f; %d triangles near)",
                 s_feet.x, s_feet.y, s_feet.z, s_placed.z, s_count);
    }
    if (s_falling > FALL_LIMIT) {
        log_warn("player",
                 "fell %.0f s with nothing to land on, from %.0f %.0f %.0f to %.0f: back where "
                 "placed, flying",
                 (double)FALL_LIMIT, s_placed.x, s_placed.y, s_placed.z, s_feet.z);
        player_place(&s_placed);
        s_fell_away = true;
    }
    *feet = s_feet;
    return true;
}

bool player_fell_away(void)
{
    bool fell = s_fell_away;
    s_fell_away = false;
    return fell;
}

int player_triangles(void)
{
    return s_count;
}

bool player_on_ground(void)
{
    return s_mover.on_ground;
}

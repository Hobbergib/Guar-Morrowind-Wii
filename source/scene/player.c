#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ogc/lwp_watchdog.h>

#include "core/gamedata.h"
#include "core/log.h"
#include "core/settings.h"
#include "physics/fixedstep.h"
#include "physics/mover.h"
#include "physics/movement.h"
#include "scene/cell.h"
#include "scene/eyepoint.h"
#include "scene/groundray.h"
#include "scene/player.h"
#include "scene/terrain.h"
#include "world/cellslots.h"

#define MAX_TRIS     2048
#define MAX_ACTORS   64 /* creatures' boxes near the player */
#define CELL_SIZE    8192.0f
#define GATHER_SLACK 32.0f /* units round the body's reach */
#define ACTORS_LIST  "pack/actors.txt"
/* Falling this long means there's nothing below (placed outside a room,
 * or through a hole in the world): give up, back where placed. */
#define FALL_LIMIT 10.0f
/* Falling this long is logged, with where the ground was lost and what's
 * under that spot (finding holes). A jump lasts about one second. */
#define FALL_REPORT 2.0f
/* OpenMW places an actor 20 above where it's put and traces it down up to
 * a cell's size (World::adjustPosition). */
#define SETTLE_LIFT  20.0f
#define SETTLE_DEPTH 8192.0f

#define MAX_RAY_TRIS 128 /* what the line down through the feet meets, when placing */

static PhysTri s_tris[MAX_TRIS];
static int s_count;
static PhysTri s_ray[MAX_RAY_TRIS];  /* 4.5 KB, in the BSS too */
static PhysBox s_actors[MAX_ACTORS]; /* 1.5 KB, with the triangles in the BSS */
static int s_actor_count;
static Mover s_mover;
static guVector s_feet;      /* where physics has the feet */
static guVector s_last_from; /* where the last physics step began */
static FixedStep s_steps;    /* physics at 60 steps a second, as OpenMW's */
static guVector s_placed;    /* where player_place() put the feet */
static f32 s_falling;        /* seconds since last standing */
static bool s_fell_away;
static bool s_landed;      /* logged where the player first stood after placing */
static bool s_first_step;  /* logged what's near on the first step after placing */
static guVector s_left;    /* where the feet last stood */
static int s_left_count;   /* the triangles near then */
static bool s_full_warned; /* logged that the triangles near didn't all fit */
static bool s_settle;      /* trace down onto the ground on the next step */
/* OpenMW's player box (base_anim.nif's "Bounding Box"), until the pack says. */
static V3 s_half = { 29.0f, 29.0f, 66.5f };
/* The first-person eye: 110 up, with no neck to turn about, until the pack
 * says (from the first-person skeleton). */
static EyePoint s_eye = { { 0.0f, 0.0f, 110.0f }, { 0.0f, 0.0f, 110.0f } };
/* OpenMW's "Always Run": no Run button is mapped on the Wii yet, so it's on
 * (OpenMW starts with it off and a Run key). */
static bool s_always_run = true;
/* The game settings movement uses (the pack's, from the load order), and a
 * fresh character's stats until there's a character (Phase 10). */
static MoveSettings s_move;
static f32 s_speed; /* what the stick moved the player by, last frame */
static const MoveStats k_fresh = { 40.0f, 5.0f, 5.0f }; /* Speed, Athletics, Acrobatics */

void player_init(void)
{
    fixedstep_init(&s_steps);
    settings_add_bool("input.always_run", &s_always_run,
                      "run, rather than walk, with the stick (its push sets the speed)");
    movement_defaults(&s_move);
    char *list = gamedata_load_text(ACTORS_LIST, NULL);
    bool have_box = false, have_eye = false;
    int gmsts = 0;
    for (char *line = list; line && *line;) {
        char *end = strchr(line, '\n');
        if (end)
            *end = '\0';
        V3 half;
        EyePoint eye;
        char name[48];
        float value;
        if (sscanf(line, "player %f %f %f", &half.x, &half.y, &half.z) == 3 && half.x > 0.0f &&
            half.y > 0.0f && half.z > 0.0f) {
            s_half = half;
            have_box = true;
        } else if (sscanf(line, "eye %f %f %f %f %f %f", &eye.neck[0], &eye.neck[1], &eye.neck[2],
                          &eye.head[0], &eye.head[1], &eye.head[2]) == 6) {
            s_eye = eye;
            have_eye = true;
        } else if (sscanf(line, "gmst %47s %f", name, &value) == 2) {
            gmsts += movement_set(&s_move, name, value);
        }
        line = end ? end + 1 : NULL;
    }
    if (have_box)
        log_info("player", "a box of half extents %.1f x %.1f x %.1f", s_half.x, s_half.y,
                 s_half.z);
    else
        log_info("player", "no player box in the pack (build it again): %.0f x %.0f x %.0f",
                 s_half.x, s_half.y, s_half.z);
    if (have_eye)
        log_info("player", "the eye %.1f up and %.1f forward, the neck %.1f below it",
                 s_eye.head[2], s_eye.head[1], s_eye.head[2] - s_eye.neck[2]);
    else
        log_info("player", "no eye in the pack (build it again): %.0f up", s_eye.head[2]);
    log_info("player", "%d game settings from the pack: walks %.0f, runs %.0f, jumps %.0f", gmsts,
             movement_walk_speed(&s_move, &k_fresh), movement_run_speed(&s_move, &k_fresh),
             movement_jump_speed(&s_move, &k_fresh, true));
    free(list);
}

void player_place(const guVector *feet, bool settle)
{
    s_feet = *feet;
    s_settle = settle;
    if (settle)
        s_feet.z += SETTLE_LIFT;
    s_last_from = s_feet;
    s_placed = *feet;
    s_falling = 0.0f;
    s_landed = false;
    s_first_step = true;
    s_left = *feet;
    s_left_count = 0;
    s_full_warned = false;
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

/* The triangles and creatures' boxes in the box round the feet, relative
 * to the feet. */
static void gather(f32 reach, f32 below, f32 above)
{
    f32 origin[3] = { s_feet.x, s_feet.y, s_feet.z };
    f32 lo[3] = { s_feet.x - reach, s_feet.y - reach, s_feet.z - below };
    f32 hi[3] = { s_feet.x + reach, s_feet.y + reach, s_feet.z + above };
    s_count = 0;
    s_actor_count = 0;
    for (int i = 0; i < cellslots_count() && s_count < MAX_TRIS; i++) {
        const CellSlot *s = cellslots_slot(i);
        if (s->state != SLOT_SHOWN)
            continue;
        if (s->terrain_ok)
            s_count += terrain_collect_collision(&s->terrain, lo, hi, origin, s_tris + s_count,
                                                 MAX_TRIS - s_count);
        if (s->cell_ok) {
            s_count += cell_collect_collision(&s->cell, lo, hi, origin, s_tris + s_count,
                                              MAX_TRIS - s_count);
            s_actor_count += cell_collect_actors(&s->cell, lo, hi, origin, s_actors + s_actor_count,
                                                 MAX_ACTORS - s_actor_count);
        }
    }
    if (s_count >= MAX_TRIS && !s_full_warned) {
        s_full_warned = true;
        log_warn("player",
                 "more than %d collision triangles near %.0f %.0f %.0f: some left out, so "
                 "there may be holes",
                 MAX_TRIS, s_feet.x, s_feet.y, s_feet.z);
    }
}

int player_log_below(const guVector *at)
{
    log_info("below", "what collides under %.0f %.0f %.0f, down to %.0f:", at->x, at->y, at->z,
             at->z - 2048.0f);
    int found = 0;
    for (int i = 0; i < cellslots_count(); i++) {
        const CellSlot *s = cellslots_slot(i);
        if (s->state != SLOT_SHOWN)
            continue;
        f32 ground;
        if (s->terrain_ok && terrain_height(&s->terrain, at->x, at->y, &ground)) {
            log_info("below", "  the land at %.1f", ground);
            found++;
        }
        if (s->cell_ok)
            found += cell_log_below(&s->cell, at->x, at->y, at->z);
    }
    if (!found)
        log_info("below", "  nothing: a hole");
    return found;
}

bool player_walk(f32 forward, f32 side, f32 yaw, f32 dt, bool jump, guVector *feet)
{
    *feet = s_feet;
    s_speed = 0.0f;
    if (!ground_loaded())
        return false;

    /* OpenMW: run or walk by the Run switch (running stays on in the air),
     * times how far the stick is pushed; a jump from the ground. */
    V3 move = movement_velocity(&s_move, &k_fresh, forward, side, yaw, s_always_run,
                                s_mover.on_ground, jump);
    s_speed = sqrtf(move.x * move.x + move.y * move.y);
    /* OpenMW's physics: fixed steps, as many as the time built up holds,
     * each with this frame's movement (a jump's too, as OpenMW's frame
     * data keeps it for all the frame's steps). */
    f32 step_dt;
    unsigned steps = fixedstep_begin(&s_steps, dt, &step_dt);
    f32 span = (f32)steps * step_dt;
    V3 in = s_mover.inertia;
    f32 along = sqrtf(move.x * move.x + move.y * move.y) + sqrtf(in.x * in.x + in.y * in.y);
    f32 fall = fabsf(in.z) * span + MOVER_GRAVITY * span * span;
    f32 rise = (move.z * (f32)steps + fmaxf(in.z, 0.0f)) * span;
    if (s_settle) {
        /* Onto the ground first, as OpenMW places actors. */
        s_settle = false;
        gather(fmaxf(s_half.x, s_half.y) + GATHER_SLACK, SETTLE_DEPTH + GATHER_SLACK,
               2.0f * s_half.z + GATHER_SLACK);
        f32 origin[3] = { s_feet.x, s_feet.y, s_feet.z };
        int rays = groundray_collect(s_feet.x, s_feet.y, s_feet.z, s_feet.z - SETTLE_DEPTH, origin,
                                     s_ray, MAX_RAY_TRIS);
        const PhysTri *line = rays < 0 ? s_tris : s_ray; /* too many: the box's */
        if (rays < 0)
            rays = s_count;
        s_mover.feet.x = s_mover.feet.y = s_mover.feet.z = 0.0f;
        if (mover_trace_down(&s_mover, SETTLE_DEPTH, s_tris, s_count, line, rays)) {
            s_feet.x += s_mover.feet.x;
            s_feet.y += s_mover.feet.y;
            s_feet.z += s_mover.feet.z;
        }
        s_last_from = s_feet;
    }
    gather(fmaxf(s_half.x, s_half.y) + along * span + MOVER_STEP_UP + GATHER_SLACK,
           MOVER_STEP_DOWN + fall + GATHER_SLACK,
           2.0f * s_half.z + MOVER_STEP_UP + fall + rise + GATHER_SLACK);
    if (s_first_step) {
        s_first_step = false;
        log_info("player", "placed at %.0f %.0f %.0f: %d collision triangles near", s_feet.x,
                 s_feet.y, s_feet.z, s_count);
    }
    s_mover.feet.x = s_mover.feet.y = s_mover.feet.z = 0.0f;
    V3 from = s_mover.feet;
    PhysWorld world = { s_tris, s_count, s_actors, s_actor_count };
    u64 start = gettime();
    for (unsigned i = 0; i < steps; i++) {
        from = s_mover.feet;
        mover_unstuck(&s_mover, move, s_tris, s_count); /* PreStep */
        mover_move_among(&s_mover, move, step_dt, &world);
    }
    if (steps) {
        fixedstep_took(&s_steps, (f32)ticks_to_microsecs(gettime() - start) * 1e-6f, steps);
        s_last_from.x = s_feet.x + from.x;
        s_last_from.y = s_feet.y + from.y;
        s_last_from.z = s_feet.z + from.z;
    }
    s_feet.x += s_mover.feet.x;
    s_feet.y += s_mover.feet.y;
    s_feet.z += s_mover.feet.z;
    /* Where it was last stuck, from the new origin (the feet). */
    s_mover.last_stuck.x -= s_mover.feet.x;
    s_mover.last_stuck.y -= s_mover.feet.y;
    s_mover.last_stuck.z -= s_mover.feet.z;
    if (s_mover.on_ground) {
        s_left = s_feet;
        s_left_count = s_count;
    }
    f32 was_falling = s_falling;
    s_falling = s_mover.on_ground ? 0.0f : s_falling + dt;
    if (was_falling < FALL_REPORT && s_falling >= FALL_REPORT && s_landed) {
        log_warn("player", "falling for %.0f s: last stood at %.0f %.0f %.0f (%d triangles near)",
                 (double)FALL_REPORT, s_left.x, s_left.y, s_left.z, s_left_count);
        player_log_below(&s_left);
    }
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
        player_place(&s_placed, false);
        s_fell_away = true;
    }
    /* Drawn between where the last step began and ended, by the time left
     * over (OpenMW's interpolateMovements). */
    f32 blend = fixedstep_blend(&s_steps);
    feet->x = s_last_from.x + (s_feet.x - s_last_from.x) * blend;
    feet->y = s_last_from.y + (s_feet.y - s_last_from.y) * blend;
    feet->z = s_last_from.z + (s_feet.z - s_last_from.z) * blend;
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

void player_box(guVector *center, guVector *half)
{
    *center = s_feet;
    center->z += s_half.z;
    *half = (guVector){ s_half.x, s_half.y, s_half.z };
}

f32 player_speed(void)
{
    return s_speed;
}

bool player_on_ground(void)
{
    return s_mover.on_ground;
}

void player_eye_offset(f32 yaw, f32 pitch, guVector *offset)
{
    f32 out[3];
    eyepoint_offset(&s_eye, yaw, pitch, out);
    offset->x = out[0];
    offset->y = out[1];
    offset->z = out[2];
}

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <ogc/lwp_watchdog.h>

#include "core/console.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "core/dice.h"
#include "core/settings.h"
#include "physics/ray.h"
#include "scene/actorai.h"
#include "scene/actors.h"
#include "scene/actorstate.h"
#include "scene/actorwalk.h"
#include "scene/actorworld.h"
#include "scene/cellview.h"
#include "world/orders.h"
#include "world/worldsave.h"

#define ACTORS_LIST "pack/actors.txt"

/* How often an actor thinks, by how far away it is (units, seconds). */
static const struct {
    f32 within, every;
} k_rates[] = {
    { 1500.0f, 1.0f / 15.0f },
    { 3000.0f, 1.0f / 10.0f },
    { 5000.0f, 1.0f / 5.0f },
    { ACTORS_RANGE, 1.0f / 3.0f },
};
#define LONGEST_STEP 0.4f /* seconds: after longer without a turn it just loses the time */
/* It's drawn this much behind its last thought but one, so that the next
 * comes in time however the frames fall: two frames at 60. */
#define DRAWN_BEHIND (2.0f / 60.0f)
#define CATCH_UP     0.15f /* how much faster or slower its time is drawn to get there */
/* A thought can take many times the usual: a creature wedged into a hillside
 * tries everything OpenMW's movement knows. One whose last took this long
 * (microseconds) waits for a frame with as much time left, for at most so
 * many times what it should. */
#define LONG_THOUGHT 1000
#define PATIENCE     4.0f
/* A standing actor's idle sways it: only once it has gone this far (units)
 * is it worth a step of physics. */
#define SWAY       4.0f
/* No box reaches farther than this from its feet (units; the game's widest,
 * a kwama queen's, some 400). */
#define REACH_ROUND 1024.0f
#define CELL_OF(x) ((int)floorf((x) / 8192.0f)) /* the exterior cell a coordinate is in */
/* Its lights are looked at again this often (seconds). */
#define RELIGHT 0.5f
/* It has fallen this far, and there's nothing below for this much more: a
 * few of the game's unused cells have no floor. OpenMW lets it fall for
 * ever; here it's put back where it last stood, and stays. */
#define FALLEN     2048.0f
#define BOTTOMLESS 8192.0f
/* Poses: how far away each step fewer is (units: every frame, every second
 * one, ...), and at most. */
#define POSE_NEAR   900.0f
#define POSE_OLDEST 6 /* frames */

_Static_assert(sizeof(Actor) <= 848, "the budget report allows 848 bytes (budget.py's SLOT_ACTOR)");
_Static_assert(sizeof(AiTask) <= 88, "and 88 for each of its packages (SLOT_TASK)");

static Dice s_dice;
static double s_now;    /* seconds of play */
static u32 s_frame = 1; /* those the world moved on in */
static bool s_updated;  /* this frame, and hasn't thought since */
static guVector s_player;
static bool s_player_solid;
static bool s_enabled = true;
static int s_pose_budget_us = 1500;
static int s_least_us = 700, s_most_us = 3000;
static bool s_no_room_warned;

/* For the actors command, over the last second. */
static struct {
    u32 thoughts, walks, poses, frames, us, most_us, gather_us, move_us;
} s_count, s_last;
static double s_counted;
/* The slowest thought since the command last asked. */
static struct {
    u32 us;
    ActorWalkCost walk; /* all 0: it took no step */
    char who[24];
} s_slowest;

static f32 turned(f32 angle)
{
    while (angle > (f32)M_PI)
        angle -= 2.0f * (f32)M_PI;
    while (angle < -(f32)M_PI)
        angle += 2.0f * (f32)M_PI;
    return angle;
}

/* Its drawn matrix and sphere, with its feet there and turned so. */
static void stand(Cell *c, const Actor *a, V3 feet, f32 yaw)
{
    GclRef *ref = &c->moved_refs[a->entry->ref];
    f32 s = sinf(yaw), co = cosf(yaw);
    const f32 *k = a->size, *m = a->middle;
    ref->matrix[0][0] = co * k[0];
    ref->matrix[0][1] = s * k[1];
    ref->matrix[0][2] = 0.0f;
    ref->matrix[0][3] = feet.x;
    ref->matrix[1][0] = -s * k[0];
    ref->matrix[1][1] = co * k[1];
    ref->matrix[1][2] = 0.0f;
    ref->matrix[1][3] = feet.y;
    ref->matrix[2][0] = ref->matrix[2][1] = 0.0f;
    ref->matrix[2][2] = k[2];
    ref->matrix[2][3] = feet.z;
    ref->center[0] = feet.x + co * m[0] + s * m[1];
    ref->center[1] = feet.y + co * m[1] - s * m[0];
    ref->center[2] = feet.z + m[2];
    ref->radius = a->radius;
}

/* The scale a placement asks for (SetScale): over the one its cell file
 * placed it with, which its size there is at. */
static void scale_to(Actor *a, const Cell *c, f32 scale)
{
    const GclRef *placed = &c->file_refs[a->entry->ref];
    const f32(*m)[4] = placed->matrix;
    f32 own = a->entry->scale, by = own != 0.0f ? scale / own : 1.0f;
    for (int k = 0; k < 3; k++)
        a->size[k] = by * sqrtf(m[0][k] * m[0][k] + m[1][k] * m[1][k] + m[2][k] * m[2][k]);
    /* Its sphere's middle, turned back out of the placement. */
    f32 yaw = atan2f(m[0][1], m[0][0]), s = sinf(yaw), co = cosf(yaw);
    f32 x = placed->center[0] - m[0][3], y = placed->center[1] - m[1][3];
    a->middle[0] = by * (co * x - s * y);
    a->middle[1] = by * (s * x + co * y);
    a->middle[2] = by * (placed->center[2] - m[2][3]);
    a->radius = placed->radius * fabsf(by);
    a->body.half = (V3){ a->entry->half[0] * by, a->entry->half[1] * by, a->entry->half[2] * by };
    a->half_height = actorworld_half_height(c, a->entry, scale);
}

/* Its body, with its feet there, at rest. */
static void place_body(const Cell *c, Actor *a, V3 feet)
{
    mover_init(&a->body, feet, a->body.half);
    a->body.flies = a->kind.flies;
    a->body.only_swims = actor_abilities(a) == GCL_ACTOR_SWIMS;
    actorworld_water(c, a->half_height, &a->body);
    a->sway = (V3){ 0.0f, 0.0f, 0.0f };
    a->put = true;
}

/* Put somewhere, by the world state: it stands there from now on. */
static void put(Cell *c, Actor *a, const WorldPlacement *p)
{
    a->known = *p;
    scale_to(a, c, p->scale);
    a->yaw = turned(p->rot[2]);
    a->pitch = p->rot[0];
    place_body(c, a, (V3){ p->pos[0], p->pos[1], p->pos[2] });
    for (int k = 0; k < 3; k++) {
        a->snaps[k].feet = a->body.feet;
        a->snaps[k].yaw = a->yaw;
    }
}

static void take_snap(Actor *a, bool looped)
{
    a->snaps[2] = a->snaps[1];
    a->snaps[1] = a->snaps[0];
    a->snaps[0] = (Snap){ .at = s_now,
                          .feet = { a->body.feet.x + a->sway.x, a->body.feet.y + a->sway.y,
                                    a->body.feet.z + a->sway.z },
                          .yaw = a->yaw,
                          .time = a->character.play.time,
                          .speed = a->character.play.speed,
                          .group = a->character.play.group,
                          .looped = looped };
}

/* Where the world state has a placed object, else its cell; and where it
 * wanders from: there, the first time. */
static void placed_at(const Cell *c, u32 r, WorldPlacement *out, V3 *home)
{
    WorldRef ref = { c->ref_ids[r].number, c->ref_ids[r].file };
    const WorldChange *w = worldstate_find(ref);
    if (w && (w->flags & WS_MOVED))
        *out = w->placement;
    else
        cell_ref_file_placement(c, r, out);
    const f32 *from = w && (w->flags & WS_HOME) ? w->home : out->pos;
    *home = (V3){ from[0], from[1], from[2] };
}

/* On the ground (scene/actorsettle.c), it begins: in its idle, wandering
 * from there. */
static void start(CellSlot *slot, Actor *a)
{
    Cell *c = &slot->cell;
    const AnimSet *set = actor_set(a);
    WorldPlacement p;
    placed_at(c, a->entry->ref, &p, &a->home);
    put(c, a, &p);
    a->body.on_ground = true; /* as OpenMW's begin; a script's SetPos may leave it in the air */
    a->stood = a->body.feet;
    a->stays = a->entry->half[2] <= 0.0f; /* without a box there's no physics to move it */
    a->started = true;
    a->last = s_now;
    a->every = k_rates[0].every;
    a->behind = a->every + DRAWN_BEHIND;
    AnimGroupId group = ANIM_GROUPS;
    if (a->alive) {
        character_init(&a->character, set);
        group = (AnimGroupId)a->character.play.group;
        actorai_begin(a, slot, &s_dice);
    } else {
        /* swimdeath where it swims, if it has one; else death1, as the long
         * dead who lie on the bottom do too. */
        bool swims =
            !(a->entry->flags & GCL_ACTOR_SETTLES) && actorworld_swims(c, p.pos[2], a->half_height);
        group = swims && set && animset_group(set, ANIM_SWIM_DEATH) ? ANIM_SWIM_DEATH : ANIM_DEATH1;
        a->character.play.group = (u8)group;
    }
    for (int k = 0; k < 3; k++)
        a->snaps[k] =
            (Snap){ .at = s_now, .feet = a->body.feet, .yaw = a->yaw, .group = (u8)group };
    stand(c, a, a->body.feet, a->yaw);
}

/* Their state, in the cell's arena, the first frame it's shown. */
static void bring_to_life(CellSlot *slot)
{
    Cell *c = &slot->cell;
    if (c->live || !c->actor_count || c->actors_refused)
        return;
    Actor *live = arena_alloc(&slot->arena, sizeof(Actor) * c->actor_count, 8);
    if (!live || !cell_moved_refs(c, &slot->arena)) {
        c->actors_refused = true;
        log_warn("actors", "%s: no room in its arena for its %u actors: they stand still",
                 slot->label, (unsigned)c->actor_count);
        return;
    }
    memset(live, 0, sizeof(Actor) * c->actor_count);
    for (u32 i = 0; i < c->actor_count; i++) {
        Actor *a = &live[i];
        const GclActor *e = a->entry = &c->actors[i];
        int m = cell_ref_model(c, e->ref);
        a->model_id = m >= 0 ? c->model_ids[m] : ASSET_NONE;
        const Model *model = assets_model(a->model_id);
        a->kind = (CharacterKind){ .biped = (e->flags & GCL_ACTOR_BIPED) != 0,
                                   .creature = !(e->flags & GCL_ACTOR_NPC),
                                   .flies = (e->flags & GCL_ACTOR_FLIES) != 0,
                                   .walk = e->walk,
                                   .run = e->run,
                                   .swim = e->swim,
                                   .fly = e->fly,
                                   .stride = e->stride,
                                   .fall = e->fall };
        a->alive = !(e->flags & GCL_ACTOR_DEAD);
        a->pose_age = 0xFF;
        a->envelopes = model ? (u16)model_envelopes(model) : 0;
        if (a->envelopes)
            a->pose = arena_alloc(&slot->arena, sizeof(SkinMtx) * a->envelopes, 32);
        if (a->envelopes && !a->pose && !s_no_room_warned) {
            s_no_room_warned = true;
            log_warn("actors", "%s: no room in its arena for everyone's pose", slot->label);
        }
    }
    c->live = live;
}

/* A step of physics as long as the time since the last, or none for one
 * that stands, or hangs in the water or the air: the velocity (to the side
 * and forward) its animation gives it, up and down too where it swims or
 * flies. */
static void walk(Actor *a, const CellSlot *slot, const f32 velocity[2], f32 dt)
{
    const V3 go = { velocity[0], velocity[1], 0.0f };
    const bool floats = a->body.flies || mover_swims(&a->body);
    const V3 steered = mover_steer(go, a->yaw, a->pitch);
    const V3 level = floats ? steered : mover_steer(go, a->yaw, 0.0f);
    bool stands = a->character.move == CHARACTER_STILL && !a->put &&
                  (floats || (a->body.on_ground && !a->body.on_slope));
    if (a->stays || dt <= 0.0f)
        return;
    const V3 was = a->sway;
    a->sway = (V3){ was.x + level.x * dt, was.y + level.y * dt, was.z + level.z * dt };
    if (stands &&
        a->sway.x * a->sway.x + a->sway.y * a->sway.y + a->sway.z * a->sway.z < SWAY * SWAY)
        return;
    V3 by = { was.x / dt, was.y / dt, was.z / dt };
    a->sway = (V3){ 0.0f, 0.0f, 0.0f };
    a->put = false;
    actorwalk_step(&a->body, slot, (int)(a->entry - slot->cell.actors), a->yaw,
                   (V3){ level.x + by.x, level.y + by.y, level.z + by.z },
                   (V3){ steered.x + by.x, steered.y + by.y, steered.z + by.z }, dt,
                   s_player_solid);
    s_count.walks++;
    s_count.gather_us += actorwalk_cost()->gather_us;
    s_count.move_us += actorwalk_cost()->move_us;
    const V3 at = a->body.feet;
    if (floats || a->body.on_ground) {
        a->stood = at;
    } else if (at.z < a->stood.z - FALLEN &&
               actorworld_clear(at, (V3){ at.x, at.y, at.z - BOTTOMLESS })) {
        log_info("actors", "%s: %s fell, with no floor below: it stays where it last stood",
                 slot->label, actor_id(&slot->cell, a));
        place_body(&slot->cell, a, a->stood);
        a->body.on_ground = true;
        a->stays = true;
        a->thinks = false;
    }
}

static f32 distance2(const Actor *a)
{
    f32 x = a->body.feet.x - s_player.x, y = a->body.feet.y - s_player.y,
        z = a->body.feet.z - s_player.z;
    return x * x + y * y + z * z;
}

/* Not in a cell that isn't one of the active ones, though its own is:
 * OpenMW takes it out of the scene there, and there's no ground yet. */
static bool in_scene(const Actor *a, const CellSlot *slot)
{
    const V3 at = a->body.feet;
    return slot->interior || cellview_shows_exterior(CELL_OF(at.x), CELL_OF(at.y));
}

static void think(Actor *a, CellSlot *slot)
{
    const Cell *cell = &slot->cell;
    const AnimSet *set = actor_set(a);
    f32 dt = (f32)(s_now - a->last);
    a->last = s_now;
    if (!set || dt <= 0.0f || !in_scene(a, slot))
        return;
    dt = fminf(dt, LONGEST_STEP);
    a->every += (dt - a->every) * 0.25f;
    s_count.thoughts++;

    actorworld_water(cell, a->half_height, &a->body);
    const bool swims = mover_swims(&a->body);
    CharacterAsk ask = { 0 };
    if (a->thinks)
        actorai_think(a, slot, distance2(a) > ACTORS_RANGE * ACTORS_RANGE, dt, &s_dice, &ask);
    a->told_at = 0;
    if (a->ai.done)
        a->done_at = s_frame;

    a->yaw = turned(a->yaw + ask.turn);
    f32 velocity[2], was = a->character.play.time;
    u8 group = a->character.play.group;
    character_step(&a->character, set, &a->kind, &ask, swims, a->body.on_ground, dt, velocity);
    bool looped = group == a->character.play.group && a->character.play.time < was;
    walk(a, slot, velocity, dt);
    take_snap(a, looped);
}

/* Its animation's time at a moment before its last thought's: back from
 * what it was then, as fast as it plays. */
static f32 drawn_time(const Actor *a, const Snap *to, double at)
{
    const AnimSet *set = actor_set(a);
    const GanGroup *g = set ? animset_group(set, (AnimGroupId)to->group) : NULL;
    f32 time = to->time - (f32)(to->at - at) * to->speed;
    if (g && to->looped && time < g->loop_start)
        time += g->loop_stop - g->loop_start;
    return time > 0.0f ? time : 0.0f;
}

/* The moment it's drawn at, and the thoughts it's between: a gets from,
 * the return value is to. */
static const Snap *drawn_between(const Actor *a, double *at, const Snap **from)
{
    *at = s_now - (double)a->behind;
    const Snap *s = a->snaps;
    int k = *at >= s[1].at ? 0 : 1;
    if (*at < s[2].at)
        *at = s[2].at;
    if (*at > s[0].at)
        *at = s[0].at;
    *from = &s[k + 1];
    return &s[k];
}

/* Where it's drawn this frame, and by which lights. */
static void show(Cell *c, Actor *a, f32 dt)
{
    /* How far behind it should be drawn follows how often it thinks; its
     * drawn time runs a little fast or slow to get there. */
    f32 want = a->every + DRAWN_BEHIND, most = CATCH_UP * dt;
    a->behind += fmaxf(-most, fminf(want - a->behind, most));
    double at;
    const Snap *from, *to = drawn_between(a, &at, &from);
    f32 span = (f32)(to->at - from->at), f = span > 0.0f ? (f32)(at - from->at) / span : 1.0f;
    V3 feet = { from->feet.x + (to->feet.x - from->feet.x) * f,
                from->feet.y + (to->feet.y - from->feet.y) * f,
                from->feet.z + (to->feet.z - from->feet.z) * f };
    stand(c, a, feet, from->yaw + turned(to->yaw - from->yaw) * f);
    a->lit -= dt;
    if (a->lit <= 0.0f) {
        a->lit = RELIGHT;
        cell_light(c, &c->moved_refs[a->entry->ref]);
    }
}

/* For the actors command: how long a thought took. */
static void clock_thought(const Cell *c, const Actor *a, u32 us, bool walked)
{
    if (us <= s_slowest.us)
        return;
    s_slowest.us = us;
    s_slowest.walk = walked ? *actorwalk_cost() : (ActorWalkCost){ 0, 0, 0 };
    snprintf(s_slowest.who, sizeof s_slowest.who, "%s", actor_id(c, a));
}

void actors_update(const guVector *player, f32 dt)
{
    s_now += dt;
    s_player = *player;
    s_player_solid = cellview_walking();
    actorai_frame(player);
    if (s_now - s_counted >= 1.0) {
        s_last = s_count;
        memset(&s_count, 0, sizeof s_count);
        s_counted = s_now;
    }
    s_count.frames += dt > 0.0f; /* not those they stand still for */
    s_frame += dt > 0.0f;
    CellSlot *cells[CELLSLOTS_ACTIVE];
    int n = cellview_active_cells(cells, CELLSLOTS_ACTIVE);
    for (int k = 0; k < n; k++) {
        CellSlot *slot = cells[k];
        Cell *c = &slot->cell;
        if (!slot->cell_ok || !c->actor_count)
            continue;
        bring_to_life(slot);
        for (u32 i = 0; c->live && i < c->actor_count; i++) {
            Actor *a = &c->live[i];
            if (c->ref_hidden[a->entry->ref])
                continue;
            if (!a->started && c->actor_settled[i])
                start(slot, a);
            else if (a->started && a->alive)
                show(c, a, dt);
        }
    }
    s_updated = true;
}

void actors_pose(Mtx view, const Frustum *frustum)
{
    u64 begin = gettime();
    CellSlot *cells[CELLSLOTS_ACTIVE];
    int n = cellview_active_cells(cells, CELLSLOTS_ACTIVE);
    /* Those due most first; then as many more as there's time for. */
    for (int round = POSE_OLDEST; round >= 1; round--) {
        for (int k = 0; k < n; k++) {
            Cell *c = &cells[k]->cell;
            for (u32 i = 0; c->live && i < c->actor_count; i++) {
                Actor *a = &c->live[i];
                if (!a->started || !a->pose || c->ref_hidden[a->entry->ref])
                    continue;
                if (round == POSE_OLDEST) {
                    const GclRef *ref = &c->refs[a->entry->ref];
                    a->in_view = frustum_sees(frustum, view, ref->center, ref->radius);
                    if (a->pose_age < 0xFE)
                        a->pose_age++;
                }
                if (!a->in_view || a->pose_age == 0 || (!a->alive && a->pose_age != 0xFF))
                    continue;
                /* How overdue it is: its age over how often it should be. */
                int often = 1 + (int)(sqrtf(distance2(a)) / POSE_NEAR);
                int due = a->pose_age == 0xFF ? POSE_OLDEST : a->pose_age / often;
                if (due < round || (round < POSE_OLDEST && a->pose_age != 0xFF &&
                                    ticks_to_microsecs(gettime() - begin) >= (u32)s_pose_budget_us))
                    continue;
                const Model *model = assets_model(a->model_id);
                const AnimSet *set = actor_set(a);
                if (!model || !set)
                    continue;
                double at;
                const Snap *from, *to = drawn_between(a, &at, &from);
                f32 time = a->alive ? drawn_time(a, to, at) : 0.0f;
                model_pose(model, set, (AnimGroupId)to->group, time, a->pose);
                a->pose_age = 0;
                s_count.poses++;
            }
        }
    }
}

const SkinMtx *actors_pose_of(const Cell *c, u32 r)
{
    int i = c->live ? cell_actor(c, r) : -1;
    return i >= 0 && c->live[i].pose && c->live[i].pose_age != 0xFF
               ? (const SkinMtx *)c->live[i].pose
               : NULL;
}

/* How much longer than it should an actor has waited to think: 1 is due. */
static f32 overdue(const Actor *a)
{
    f32 d2 = distance2(a), every = 0.0f;
    for (size_t k = 0; k < sizeof k_rates / sizeof k_rates[0] && every == 0.0f; k++)
        if (d2 <= k_rates[k].within * k_rates[k].within)
            every = k_rates[k].every * (a->in_view || k > 0 ? 1.0f : 1.5f);
    if (every == 0.0f && a->thinks && actorai_travels(a))
        every = k_rates[sizeof k_rates / sizeof k_rates[0] - 1].every; /* wherever it is */
    return every > 0.0f ? (f32)(s_now - a->last) / every : 0.0f;
}

void actors_think(f32 frame_ms, f32 budget_ms)
{
    if (!s_updated || !s_enabled)
        return;
    s_updated = false;
    u64 begin = gettime();
    f32 left = (budget_ms - frame_ms) * 1000.0f;
    u32 most = (u32)fmaxf((f32)s_least_us, fminf(left, (f32)s_most_us));
    CellSlot *cells[CELLSLOTS_ACTIVE];
    int n = cellview_active_cells(cells, CELLSLOTS_ACTIVE);
    u32 us = 0;
    do {
        Actor *next = NULL;
        CellSlot *where = NULL;
        f32 longest = 1.0f;
        for (int k = 0; k < n; k++) {
            Cell *c = &cells[k]->cell;
            for (u32 i = 0; c->live && i < c->actor_count; i++) {
                Actor *a = &c->live[i];
                if (!a->started || !a->alive || c->ref_hidden[a->entry->ref])
                    continue;
                f32 waits = overdue(a);
                if (waits < longest ||
                    (a->took > LONG_THOUGHT && waits < PATIENCE && (f32)a->took > left - (f32)us))
                    continue;
                longest = waits;
                next = a;
                where = cells[k];
            }
        }
        if (!next)
            break;
        u32 walks = s_count.walks, before = us;
        think(next, where);
        us = (u32)ticks_to_microsecs(gettime() - begin);
        next->took = (u16)(us - before < 0xFFFF ? us - before : 0xFFFF);
        clock_thought(&where->cell, next, us - before, s_count.walks > walks);
    } while (us < most);
    s_count.us += us;
    if (us > s_count.most_us)
        s_count.most_us = us;
}

/* Where it is now, for scripts and the world state. */
static void where_now(const Actor *a, WorldPlacement *out)
{
    *out = a->known;
    if (!a->started || !a->alive)
        return;
    out->pos[0] = a->body.feet.x + a->sway.x;
    out->pos[1] = a->body.feet.y + a->sway.y;
    out->pos[2] = a->body.feet.z + a->sway.z;
    out->rot[0] = a->pitch;
    out->rot[2] = a->yaw;
}

bool actors_placement(const Cell *c, u32 r, WorldPlacement *out)
{
    int i = c->live ? cell_actor(c, r) : -1;
    if (i < 0 || !c->live[i].started)
        return false;
    /* A script has just put it somewhere, and it isn't there yet
     * (actors_keep, at the start of the next frame). */
    const WorldChange *w = worldstate_find((WorldRef){ c->ref_ids[r].number, c->ref_ids[r].file });
    if (w && (w->flags & WS_MOVED) &&
        memcmp(&w->placement, &c->live[i].known, sizeof w->placement) != 0)
        *out = w->placement;
    else
        where_now(&c->live[i], out);
    return true;
}

bool actors_keep(Cell *c, u32 i, const WorldChange *w)
{
    Actor *a = c->live ? &c->live[i] : NULL;
    if (!a || !a->started)
        return false;
    WorldPlacement p;
    if (w && (w->flags & WS_MOVED))
        p = w->placement;
    else
        cell_ref_file_placement(c, a->entry->ref, &p);
    if (memcmp(&p, &a->known, sizeof p) != 0) {
        put(c, a, &p);
        stand(c, a, a->body.feet, a->yaw);
    }
    return true;
}

/* What it's at to its order, and where it is to the world state: false if
 * that's full. */
static bool store(const Cell *c, Actor *a)
{
    static bool s_warned;
    if (!a->started || !a->alive)
        return true;
    const AiTask *task = a->thinks ? ai_sequence_now(&a->ai) : NULL;
    if (task && task->what.kind == AI_WANDER && task->has_home)
        a->home = task->home;
    if (!actorai_keep(a, c) && !s_warned) {
        s_warned = true;
        log_warn("actors", "no room to remember what more than %u actors were at",
                 (unsigned)orders_count());
    }
    WorldPlacement now;
    where_now(a, &now);
    const WorldRef ref = actor_ref(c, a);
    const WorldChange *w = worldstate_find(ref);
    const f32 home[3] = { a->home.x, a->home.y, a->home.z };
    /* A script may have given it another place to wander round, where it stands. */
    if (memcmp(&now, &a->known, sizeof now) == 0 &&
        (!w || !(w->flags & WS_HOME) || memcmp(w->home, home, sizeof home) == 0))
        return true;
    a->known = now;
    if (worldstate_move(ref, &now) != WS_OK) {
        log_warn("actors", "the world state is full: actors go back where they were");
        return false;
    }
    worldstate_set_home(ref, home); /* the change is there: never full */
    return true;
}

static void store_all(Cell *c)
{
    for (u32 i = 0; c->live && i < c->actor_count; i++)
        if (!store(c, &c->live[i]))
            return;
}

void actors_leave(CellSlot *slot)
{
    if (!slot->cell_ok)
        return;
    store_all(&slot->cell);
    actorai_leave(slot);
}

void actors_store_all(void)
{
    for (int i = 0; i < cellslots_count(); i++) {
        CellSlot *s = cellslots_slot(i);
        if (s->state == SLOT_SHOWN && s->cell_ok)
            store_all(&s->cell);
    }
}

bool actors_left_cell(const CellSlot *slot, u32 i, WorldPlacement *out)
{
    const Cell *c = &slot->cell;
    const Actor *a = c->live ? &c->live[i] : NULL;
    if (slot->interior || !a || !a->started || !a->alive || c->ref_hidden[a->entry->ref])
        return false;
    where_now(a, out);
    if (CELL_OF(out->pos[0]) == slot->x && CELL_OF(out->pos[1]) == slot->y)
        return false;
    const AiTask *now = a->thinks ? ai_sequence_now(&a->ai) : NULL;
    return !now || now->what.kind != AI_WANDER || !now->has_home ||
           CELL_OF(now->home.x) != slot->x || CELL_OF(now->home.y) != slot->y;
}

void actors_stop(CellSlot *slot, u32 i)
{
    Cell *c = &slot->cell;
    if (!c->live)
        return;
    store(c, &c->live[i]);
    c->live[i].started = false; /* begins again as it's stored then, if it comes back */
    c->actor_settled[i] = 0;
}

void actors_carry(const CellSlot *from, u32 i, CellSlot *to)
{
    Cell *c = &to->cell;
    bring_to_life(to);
    if (!from->cell.live || !c->live)
        return;
    Actor *a = c->live;
    const Actor own = *a;
    *a = from->cell.live[i];
    a->entry = own.entry;
    a->model_id = own.model_id;
    a->pose = own.pose;
    a->pose_age = own.pose_age;
    a->ai = own.ai;
    a->lit = 0.0f;
    a->started = true;
    c->actor_settled[0] = 1;
    if (a->alive)
        actorai_begin(a, to, &s_dice);
    stand(c, a, a->body.feet, a->yaw);
}

/* The live actor with this identity in the active cells, or NULL. */
static Actor *find_live(WorldRef ref)
{
    CellSlot *cells[CELLSLOTS_ACTIVE];
    int n = cellview_active_cells(cells, CELLSLOTS_ACTIVE);
    for (int k = 0; k < n; k++) {
        const Cell *c = &cells[k]->cell;
        for (u32 i = 0; c->live && i < c->actor_count; i++) {
            const WorldRef id = actor_ref(c, &c->live[i]);
            if (id.number != ref.number || id.file != ref.file || !c->live[i].started)
                continue; /* or gone from its own cell: a stray's comes later */
            return &c->live[i];
        }
    }
    return NULL;
}

bool actors_tell(WorldRef ref, const AiPackage *package)
{
    const WorldOrder *order = orders_tell(ref, package);
    if (!order) {
        log_warn("actors", "no room to tell more than %u actors what to do",
                 (unsigned)orders_count());
        return false;
    }
    Actor *a = find_live(ref);
    if (a && a->alive && a->thinks) {
        ai_sequence_give(&a->ai, &order->package, &s_dice);
        a->told_at = s_frame;
        a->home = a->body.feet; /* what it's told is about where it begins it */
    } else {
        worldstate_set_flags(ref, WS_HOME, false);
    }
    return true;
}

bool actors_set_hello(WorldRef ref, int hello)
{
    if (!orders_set_hello(ref, hello))
        return false;
    Actor *a = find_live(ref);
    if (a)
        a->hello = (u8)(orders_find(ref)->hello - 1);
    return true;
}

AiKind actors_ai_kind(WorldRef ref)
{
    const Actor *a = find_live(ref);
    if (!a || !a->alive || !a->thinks)
        return AI_NONE;
    /* OpenMW's would have begun what it was told a frame ago. */
    if (a->told_at && a->told_at != s_frame)
        return (AiKind)a->ai.tasks[0].what.kind;
    return (AiKind)a->ai.last;
}

bool actors_ai_done(WorldRef ref)
{
    const Actor *a = find_live(ref);
    /* It's so until OpenMW's next frame, unless nothing's left to do then. */
    return a && a->alive && a->thinks && a->ai.done && (!a->ai.count || s_frame - a->done_at <= 1);
}

/* It's alive here, and has a box to be met by. */
static bool stands(const Cell *c, const Actor *a)
{
    return a->started && a->alive && !a->stays && !c->ref_hidden[a->entry->ref];
}

bool actors_ray(const f32 from[3], const f32 dir[3], f32 max, ActorHit *out)
{
    CellSlot *cells[CELLSLOTS_ACTIVE];
    int n = cellview_active_cells(cells, CELLSLOTS_ACTIVE);
    const V3 along = { dir[0], dir[1], dir[2] };
    bool found = false;
    for (int k = 0; k < n; k++) {
        const Cell *c = &cells[k]->cell;
        for (u32 i = 0; c->live && i < c->actor_count; i++) {
            const Actor *a = &c->live[i];
            const f32 far = max + REACH_ROUND;
            if (!stands(c, a) || fabsf(a->body.feet.x - from[0]) > far ||
                fabsf(a->body.feet.y - from[1]) > far)
                continue;
            f32 half[3], middle[3], d;
            cell_actor_box(a->entry, a->yaw, half, middle);
            const V3 to = { a->body.feet.x + middle[0] - from[0],
                            a->body.feet.y + middle[1] - from[1],
                            a->body.feet.z + middle[2] - from[2] };
            if (!ray_hits_box(along, to, (V3){ half[0], half[1], half[2] }, &d) || d >= max)
                continue;
            max = d;
            *out = (ActorHit){ cells[k], a->entry->ref, d };
            found = true;
        }
    }
    return found;
}

int actors_in_box(const f32 lo[3], const f32 hi[3], ActorBox *out, int max)
{
    CellSlot *cells[CELLSLOTS_ACTIVE];
    int n = cellview_active_cells(cells, CELLSLOTS_ACTIVE), found = 0;
    for (int k = 0; k < n; k++) {
        const Cell *c = &cells[k]->cell;
        for (u32 i = 0; c->live && i < c->actor_count && found < max; i++) {
            Actor *a = &c->live[i];
            if (!stands(c, a))
                continue;
            ActorBox *b = &out[found];
            const f32 feet[3] = { a->body.feet.x, a->body.feet.y, a->body.feet.z };
            bool in = true;
            cell_actor_box(a->entry, a->yaw, b->half, b->center);
            for (int j = 0; j < 3; j++) {
                b->center[j] += feet[j];
                in = in && b->center[j] + b->half[j] >= lo[j] && b->center[j] - b->half[j] <= hi[j];
            }
            b->who = a;
            found += in;
        }
    }
    return found;
}

void actors_avoid_door(Actor *who, const CellSlot *slot, u32 door)
{
    if (who->thinks)
        actorai_avoid(who, slot, door);
}

void actors_resume(void)
{
    for (int k = 0; k < cellslots_count(); k++) {
        CellSlot *s = cellslots_slot(k);
        for (u32 i = 0; s->state == SLOT_SHOWN && s->cell.live && i < s->cell.actor_count; i++) {
            s->cell.live[i].started = false;
            s->cell.actor_settled[i] = 0;
        }
    }
}

const char *actors_playing(const Cell *c, u32 r)
{
    int i = c->live ? cell_actor(c, r) : -1;
    return i >= 0 && c->live[i].started ? animset_name((AnimGroupId)c->live[i].character.play.group)
                                        : "";
}

/* actors            how many there are and what they cost
 * actors list       each, and what it's doing
 * actors seed <n>   the random numbers from here on (scripted runs) */
static void cmd_actors(int argc, char **argv)
{
    if (argc >= 3 && strcmp(argv[1], "seed") == 0) {
        dice_seed(&s_dice, (uint32_t)strtoul(argv[2], NULL, 10));
        console_printf("random numbers from %s", argv[2]);
        return;
    }
    bool list = argc >= 2 && strcmp(argv[1], "list") == 0;
    CellSlot *cells[CELLSLOTS_ACTIVE];
    int n = cellview_active_cells(cells, CELLSLOTS_ACTIVE), total = 0, walking = 0, dead = 0;
    size_t room = 0;
    for (int k = 0; k < n; k++) {
        const Cell *c = &cells[k]->cell;
        for (u32 i = 0; c->live && i < c->actor_count; i++) {
            const Actor *a = &c->live[i];
            room += sizeof *a + a->envelopes * sizeof(SkinMtx);
            if (!a->started || c->ref_hidden[a->entry->ref])
                continue;
            total++;
            dead += !a->alive;
            walking += a->alive && a->character.move != CHARACTER_STILL;
            if (!list || !a->alive)
                continue;
            console_printf("%-20.20s %-8s %-11s %6.0f %6.0f %5.0f, %4.0f off", actor_id(c, a),
                           a->thinks ? actorai_doing(a) : "stands",
                           animset_name((AnimGroupId)a->character.play.group), a->body.feet.x,
                           a->body.feet.y, a->body.feet.z, sqrtf(distance2(a)));
        }
    }
    u32 frames = s_last.frames ? s_last.frames : 1, walks = s_last.walks ? s_last.walks : 1;
    console_printf("%d actors (%d dead), %d moving; %u KB", total, dead, walking,
                   (unsigned)(room / 1024));
    console_printf("the last second: %u thoughts, %.2f ms a frame, at most %.2f; %u poses",
                   (unsigned)s_last.thoughts, s_last.us / 1000.0f / frames,
                   s_last.most_us / 1000.0f, (unsigned)s_last.poses);
    console_printf("%u steps, each %.2f ms finding what's near and %.2f moving",
                   (unsigned)s_last.walks, s_last.gather_us / 1000.0f / walks,
                   s_last.move_us / 1000.0f / walks);
    console_printf("the slowest thought since: %s, %.2f ms (%.2f finding %d triangles, "
                   "%.2f moving)",
                   s_slowest.who, s_slowest.us / 1000.0f, s_slowest.walk.gather_us / 1000.0f,
                   s_slowest.walk.triangles, s_slowest.walk.move_us / 1000.0f);
    s_slowest.us = 0;
}

void actors_init(void)
{
    dice_seed(&s_dice, (uint32_t)gettime());
    settings_add_bool("actors.think", &s_enabled,
                      "creatures and people move by themselves (off: they stand still)");
    settings_add_int("actors.least_us", &s_least_us, 0, 16000,
                     "time their thinking always gets each frame (microseconds)");
    settings_add_int("actors.most_us", &s_most_us, 0, 16000,
                     "the most it gets, when a frame has time left");
    settings_add_int("actors.pose_us", &s_pose_budget_us, 0, 16000,
                     "time for posing them each frame, past those overdue");
    console_add_command("actors", "actors [list]     who's alive round here, and what it costs",
                        cmd_actors);
    char *text = gamedata_load_text(ACTORS_LIST, NULL);
    for (char *line = text; line && *line;) {
        char *end = strchr(line, '\n');
        if (end)
            *end = '\0';
        char name[48];
        float value;
        if (sscanf(line, "gmst %47s %f", name, &value) == 2) {
            if (strcasecmp(name, "fSwimHeightScale") == 0)
                actorworld_set_swim_height(value);
            else
                actorai_set(name, value);
        }
        line = end ? end + 1 : NULL;
    }
    free(text);
}

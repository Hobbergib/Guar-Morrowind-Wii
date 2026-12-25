#include <math.h>
#include <string.h>
#include <strings.h>

#include "scene/actorai.h"
#include "scene/actorworld.h"
#include "scene/cellview.h"
#include "scene/doors.h"
#include "scene/player.h"
#include "world/gametime.h"
#include "world/globals.h"
#include "world/orders.h"

#define EYES       0.9f   /* of half its box above its middle (PhysicsSystem::getLineOfSight) */
#define DOOR_CROWD 100.0f /* those this near one that makes way for a door do too */
/* getPathfindingAgentBounds: outside, one size for all (OpenMW's "default
 * actor pathfind half extents"). */
#define AGENT_OUTSIDE ((V3){ 29.28f, 28.48f, 66.5f })

static f32 s_idle_chance = 0.75f; /* fIdleChanceMultiplier, till the pack's is read */
static f32 s_hours_a_second;      /* of game time */
/* Greeting the player: units a point of the Hello setting, for how many
 * seconds, and how far off they have to go before it does again. */
static f32 s_greet_distance = 6.0f, s_greet_seconds = 4.0f, s_greet_again = 512.0f;
static V3 s_player;

/* What the AI's questions are asked with. */
typedef struct Asking {
    ActorWorld world; /* first: actorworld.c's own answers take it as theirs */
    Actor *actor;
} Asking;

void actorai_set(const char *name, f32 value)
{
    if (strcasecmp(name, "fIdleChanceMultiplier") == 0)
        s_idle_chance = value;
    else if (strcasecmp(name, "iMaxActivateDist") == 0)
        actorworld_set_reach(value);
    else if (strcasecmp(name, "iGreetDistanceMultiplier") == 0)
        s_greet_distance = value;
    else if (strcasecmp(name, "iGreetDuration") == 0)
        s_greet_seconds = value;
    else if (strcasecmp(name, "fGreetDistanceReset") == 0)
        s_greet_again = value;
}

void actorai_frame(const guVector *player)
{
    const struct GameTime *time = globals_time();
    s_player = (V3){ player->x, player->y, player->z };
    s_hours_a_second = time ? time->scale / 3600.0f : 0.0f;
}

/* Calls test with each live actor of the active cells until one says true. */
static bool any_live(bool (*test)(Actor *actor, const Cell *cell, void *ctx), void *ctx)
{
    CellSlot *cells[CELLSLOTS_ACTIVE];
    int n = cellview_active_cells(cells, CELLSLOTS_ACTIVE);
    for (int k = 0; k < n; k++) {
        const Cell *c = &cells[k]->cell;
        for (u32 i = 0; c->live && i < c->actor_count; i++)
            if (c->live[i].started && test(&c->live[i], c, ctx))
                return true;
    }
    return false;
}

static bool same_ref(WorldRef a, WorldRef b)
{
    return a.number == b.number && a.file == b.file;
}

static bool is_player(const char *id)
{
    return strcasecmp(id, "player") == 0;
}

/* Two tasks are about the same one. */
static bool same_target(const AiTask *a, const AiTask *b)
{
    if (a->found && b->found)
        return same_ref(a->who, b->who);
    return strcasecmp(a->what.target, b->what.target) == 0;
}

/* getHalfExtents, as AiFollow counts it. */
static f32 girth_of(const Actor *a)
{
    return a->kind.creature ? a->body.half.y : 64.0f;
}

typedef struct Search {
    AiTask *task;
    const Actor *found;
    bool hidden;
} Search;

/* The one it found before, else the first with the ID. */
static bool is_target(Actor *a, const Cell *c, void *ctx)
{
    Search *s = ctx;
    AiTask *t = s->task;
    const WorldRef ref = actor_ref(c, a);
    if (t->found ? !same_ref(t->who, ref) : strcasecmp(t->what.target, actor_id(c, a)) != 0)
        return false;
    t->found = true;
    t->who = ref;
    s->found = a;
    s->hidden = c->ref_hidden[a->entry->ref];
    return true;
}

typedef struct Followers {
    const AiTask *task; /* the actor's own */
    AiOther *other;
} Followers;

static bool count_follower(Actor *a, const Cell *c, void *ctx)
{
    const Followers *f = ctx;
    if (!a->alive || !a->thinks || c->ref_hidden[a->entry->ref])
        return false;
    const AiTask *t = ai_sequence_follows(&a->ai);
    if (!t || !same_target(t, f->task))
        return false;
    f->other->followers++;
    f->other->widest = fmaxf(f->other->widest, girth_of(a));
    if (t->number < f->task->number)
        f->other->first = false;
    return false;
}

/* Whom one follows is the player, or among those. */
static bool follows_one_of(const AiTask *t, const ActorAt *those, int count)
{
    if (is_player(t->what.target))
        return true;
    for (int i = 0; i < count; i++) {
        const Cell *c = &those[i].slot->cell;
        const Actor *a = &c->live[those[i].index];
        if (t->found ? same_ref(t->who, actor_ref(c, a))
                     : strcasecmp(t->what.target, actor_id(c, a)) == 0)
            return true;
    }
    return false;
}

int actorai_followers(ActorAt *out, int max)
{
    CellSlot *cells[CELLSLOTS_ACTIVE];
    int n = cellview_active_cells(cells, CELLSLOTS_ACTIVE), count = 0, before;
    bool in;
    do { /* the player's, then theirs, till there are no more */
        before = count;
        for (int k = 0; k < n; k++) {
            const Cell *c = &cells[k]->cell;
            for (u32 i = 0; c->live && i < c->actor_count && count < max; i++) {
                const Actor *a = &c->live[i];
                if (!a->started || !a->alive || !a->thinks || c->ref_hidden[a->entry->ref])
                    continue;
                const AiTask *t = ai_sequence_follows(&a->ai);
                in = false;
                for (int j = 0; j < count; j++)
                    in = in || (out[j].slot == cells[k] && out[j].index == i);
                if (t && !in && follows_one_of(t, out, count))
                    out[count++] = (ActorAt){ cells[k], i };
            }
        }
    } while (count > before);
    return count;
}

static bool find(void *ctx, AiTask *task, AiOther *out)
{
    (void)ctx;
    *out = (AiOther){ .at = s_player, .girth = 64.0f, .first = true };
    if (!is_player(task->what.target)) {
        Search s = { task, NULL, false };
        if (!any_live(is_target, &s) || s.hidden)
            return false;
        out->at = s.found->body.feet;
        out->girth = girth_of(s.found);
        out->handle = (void *)s.found;
    }
    if (task->what.kind == AI_FOLLOW)
        any_live(count_follower, &(Followers){ task, out });
    return true;
}

static V3 eyes_of(const Actor *a)
{
    f32 half[3], center[3];
    cell_actor_box(a->entry, a->yaw, half, center);
    const V3 feet = a->body.feet;
    return (V3){ feet.x + center[0], feet.y + center[1], feet.z + center[2] + EYES * half[2] };
}

static bool sees(void *ctx, const AiOther *other)
{
    V3 to;
    if (other->handle) {
        to = eyes_of(other->handle);
    } else {
        guVector center, half;
        player_box(&center, &half);
        to = (V3){ center.x, center.y, center.z + EYES * half.z };
    }
    return actorworld_clear(eyes_of(((const Asking *)ctx)->actor), to);
}

static bool in_cell(void *ctx, const char *interior)
{
    const char *name = ((const Asking *)ctx)->world.in->cell.display_name;
    return name && strcasecmp(name, interior) == 0;
}

static bool in_square(void *ctx, f32 x, f32 y)
{
    const Asking *a = ctx;
    const V3 at = a->actor->body.feet;
    return !a->world.in->interior && floorf(x / 8192.0f) == floorf(at.x / 8192.0f) &&
           floorf(y / 8192.0f) == floorf(at.y / 8192.0f);
}

static bool door_turns(void *ctx, const void *cell, u32 door)
{
    (void)ctx;
    return doors_moving(cell, door);
}

static u16 *room(void *ctx, int places)
{
    return arena_alloc(&((const Asking *)ctx)->world.slot->arena, sizeof(u16) * (size_t)places, 4);
}

static AiPackage package_of(const Cell *c, const GclPackage *p)
{
    static const s8 k_kinds[] = { [0] = AI_NONE,
                                  [GCL_PACKAGE_WANDER] = AI_WANDER,
                                  [GCL_PACKAGE_TRAVEL] = AI_TRAVEL,
                                  [GCL_PACKAGE_FOLLOW] = AI_FOLLOW,
                                  [GCL_PACKAGE_ESCORT] = AI_ESCORT,
                                  [GCL_PACKAGE_ACTIVATE] = AI_ACTIVATE };
    AiPackage out = { .kind = p->kind < sizeof k_kinds ? k_kinds[p->kind] : AI_NONE,
                      .repeats = p->repeats != 0,
                      .distance = p->distance,
                      .hours = (f32)p->hours,
                      .to = { p->position[0], p->position[1], p->position[2] },
                      .target = p->target ? cell_string(c, p->target) : "",
                      .cell = p->cell ? cell_string(c, p->cell) : "" };
    memcpy(out.idles, p->idles, sizeof out.idles);
    return out;
}

/* Its own packages: whose turn it is and which are gone, as its order says. */
static int own_packages(const Actor *a, const Cell *c, const WorldOrder *o, AiTask *tasks)
{
    const GclPackage *packages = (const GclPackage *)(c->file + a->entry->packages);
    const int count = a->entry->package_count, first = o && count ? o->first % count : 0;
    int n = 0;
    for (int k = 0; k < count; k++) {
        const int i = (first + k) % count;
        if (o && i < 16 && (o->gone >> i & 1))
            continue;
        tasks[n].what = package_of(c, &packages[i]);
        tasks[n++].index = (u8)i;
    }
    return n;
}

/* What a script told it last, else its own packages, from where it had got to. */
static void resume(Actor *a, const CellSlot *slot, Dice *dice)
{
    const Cell *c = &slot->cell;
    const WorldOrder *o = orders_find(actor_ref(c, a));
    AiTask *tasks = a->ai.tasks;
    int count = 0;
    a->hello = o && o->hello ? (u8)(o->hello - 1) : a->entry->hello;
    if (!a->thinks)
        return;
    if (o && o->told) {
        if (o->package.kind != AI_NONE)
            tasks[count++].what = o->package;
    } else {
        count = own_packages(a, c, o, tasks);
    }
    ai_sequence_init(&a->ai, tasks, count, dice);
    if (!count)
        return;
    a->ai.last = tasks[0].what.kind; /* what scripts see till it thinks: it did that before */
    if (o && !o->waiting) {
        tasks[0].hours_left = o->hours_left;
        tasks[0].spotted = o->spotted;
    }
    AiTask *follows = ai_sequence_follows(&a->ai);
    if (follows && o && o->number)
        follows->number = o->number;
    if (tasks[0].what.kind == AI_WANDER) {
        tasks[0].home = a->home;
        tasks[0].has_home = true;
    }
}

void actorai_begin(Actor *a, CellSlot *slot, Dice *dice)
{
    const size_t room = a->entry->package_count ? a->entry->package_count : 1;
    a->thinks = !a->stays && actor_abilities(a); /* isMobile */
    if (a->thinks && !a->ai.tasks)               /* it has them already if it was here before */
        a->ai.tasks = arena_alloc(&slot->arena, sizeof(AiTask) * room, 4);
    a->thinks = a->thinks && a->ai.tasks;
    resume(a, slot, dice);
}

bool actorai_keep(const Actor *a, const Cell *c)
{
    const WorldRef ref = actor_ref(c, a);
    const WorldOrder *o = orders_find(ref);
    const AiTask *now = ai_sequence_now(&a->ai), *follows = ai_sequence_follows(&a->ai);
    if (!a->thinks)
        return true;
    if (!o && !follows && a->ai.count == a->entry->package_count && (!now || now->index == 0))
        return true; /* as its record begins */
    u16 gone = (u16)((1u << a->entry->package_count) - 1);
    for (int i = 0; i < a->ai.count; i++)
        gone &= (u16) ~(1u << a->ai.tasks[i].index);
    return orders_progress(ref, !now, now ? now->index : 0, gone, now ? now->hours_left : 0.0f,
                           now && now->spotted, follows ? follows->number : 0);
}

void actorai_avoid(Actor *a, const CellSlot *slot, u32 door)
{
    const f32(*m)[4] = slot->cell.refs[door].matrix;
    ai_sequence_avoid(&a->ai, (V3){ m[0][3], m[1][3], m[2][3] }, slot, door);
}

/* AiAvoidDoor::execute: "make all nearby actors also avoid the door". */
static bool crowd_avoids(Actor *a, const Cell *c, void *ctx)
{
    const Actor *first = ctx;
    const V3 at = a->body.feet, by = first->body.feet;
    const f32 x = at.x - by.x, y = at.y - by.y, z = at.z - by.z;
    if (a->alive && a->thinks && !c->ref_hidden[a->entry->ref] &&
        x * x + y * y + z * z <= DOOR_CROWD * DOOR_CROWD)
        ai_sequence_avoid(&a->ai, first->ai.avoid.door, first->ai.avoid.cell,
                          first->ai.avoid.index);
    return false;
}

void actorai_think(Actor *a, CellSlot *slot, bool far, f32 dt, Dice *dice, CharacterAsk *ask)
{
    Cell *cell = &slot->cell;
    const AnimSet *set = actor_set(a);
    const bool swims = mover_swims(&a->body);
    Asking ctx = { { slot, (int)(a->entry - cell->actors), actorworld_cell_at(slot, a->body.feet) },
                   a };
    AiWorld world = { .dice = dice,
                      .idle_chance = s_idle_chance,
                      .hours_a_second = s_hours_a_second,
                      .player = s_player,
                      .greets_within = a->entry->flags & GCL_ACTOR_SPEAKS
                                           ? (f32)a->hello * s_greet_distance
                                           : 0.0f,
                      .greets_for = s_greet_seconds,
                      .greets_again = s_greet_again,
                      .find = find,
                      .sees = sees,
                      .in_cell = in_cell,
                      .in_square = in_square,
                      .turns = door_turns,
                      .room = room };
    actorworld_answer(&world, &ctx.world);
    const bool stands = a->body.on_ground;
    AiBody body = { .position = a->body.feet,
                    .yaw = a->yaw,
                    .pitch = a->pitch,
                    .half_x = a->body.half.x,
                    .half_y = a->body.half.y,
                    .height = a->body.half.z,
                    .girth = girth_of(a),
                    .walk_speed =
                        character_max_speed(&a->character, &a->kind, false, swims, stands),
                    .run_speed = character_max_speed(&a->character, &a->kind, true, swims, stands),
                    .effort = character_effort(&a->character),
                    .runs = a->character.run,
                    .opens_doors = a->kind.biped };
    const V3 agent = slot->interior ? a->body.half : AGENT_OUTSIDE;
    body.agent_height = agent.z;
    body.agent_reach = fmaxf(agent.x, fmaxf(agent.y, agent.z));
    body.swims = swims;
    body.only_swims = a->body.only_swims;
    body.only_flies = actor_abilities(a) == GCL_ACTOR_FLIES;
    /* canActorMoveByZAxis; canSwim: on two legs too. */
    body.by_z =
        a->kind.flies || (swims && (actor_abilities(a) & (GCL_ACTOR_SWIMS | GCL_ACTOR_BIPED)));
    for (int i = 2; i <= 9; i++) {
        AnimGroupId id = (AnimGroupId)(ANIM_IDLE2 + i - 2);
        if (animset_group(set, id))
            body.idles |= (u16)(1u << i);
        if (character_idles(&a->character, id))
            body.idle = (u8)i;
    }
    AiOrders orders;
    ai_sequence_step(&a->ai, &world, &body, far, dt, &orders);
    if (a->ai.avoid.on)
        any_live(crowd_avoids, a);
    if (orders.idle)
        character_play_idle(&a->character, set, (AnimGroupId)(ANIM_IDLE2 + orders.idle - 2));
    *ask = (CharacterAsk){ orders.side, orders.forward, orders.turn, orders.run };
    a->pitch = fmaxf(-(f32)M_PI_2, fminf(a->pitch + orders.tilt, (f32)M_PI_2));
}

bool actorai_travels(const Actor *a)
{
    const AiTask *now = ai_sequence_now(&a->ai);
    return now && now->what.kind == AI_TRAVEL;
}

void actorai_leave(const CellSlot *slot)
{
    for (int k = 0; k < cellslots_count(); k++) {
        const CellSlot *s = cellslots_slot(k);
        for (u32 i = 0; s->state == SLOT_SHOWN && s->cell.live && i < s->cell.actor_count; i++) {
            Actor *a = &s->cell.live[i];
            if (!a->thinks)
                continue;
            ai_sequence_forget(&a->ai, &slot->cell.grid);
            if (a->ai.avoid.cell == slot)
                a->ai.avoid.on = false;
        }
    }
}

const char *actorai_doing(const Actor *a)
{
    static const char *const k_wandering[] = { "chooses", "idles", "sets off", "walks" };
    const AiTask *now = ai_sequence_now(&a->ai);
    if (a->ai.greeting.state == GREETING_NOW)
        return "greets";
    if (!now)
        return "has done";
    switch ((AiKind)now->what.kind) {
    case AI_WANDER: return k_wandering[a->ai.wander.state];
    case AI_TRAVEL: return "travels";
    case AI_FOLLOW: return now->spotted ? "follows" : "waits for";
    case AI_ESCORT: return "leads";
    default: return "?";
    }
}

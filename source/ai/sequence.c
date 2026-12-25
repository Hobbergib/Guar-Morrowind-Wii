/* A port of OpenMW's AiSequence, as the header says, for the packages an
 * actor's record and its scripts give. Fighting, fleeing and the like come
 * with what starts them. */
#include <math.h>
#include <stddef.h>

#include "ai/sequence.h"
#include "ai/travel.h"

#define AVOIDS_FOR 1.0f                  /* seconds at a time */
#define AVOIDED    10.0f                 /* units: less than this, and it hasn't moved */
#define WAYS       4                     /* MAX_DIRECTIONS */
#define TURNED     ((float)M_PI / 36.0f) /* 5 degrees */

static uint32_t s_followers; /* mFollowIndexCounter */

static void make_task(AiTask *t, const AiPackage *p, Dice *dice)
{
    *t = (AiTask){ .what = *p,
                   .index = t->index,
                   .hours_left = p->hours,
                   .reaction = ai_reaction_start(dice),
                   .left = TRAVEL_LEFT,
                   .behind = ESCORT_BEHIND };
    if (p->kind == AI_FOLLOW)
        t->number = ++s_followers;
}

/* The first task's turn begins. */
static void begin(AiSequence *seq)
{
    if (!seq->count)
        return;
    const AiTask *t = &seq->tasks[0];
    pathwalk_init(&seq->walk, t->reaction, t->what.kind != AI_WANDER);
    seq->wander.has_destination = false;
    seq->walk.turn_checks = t->turn_checks;
}

void ai_sequence_init(AiSequence *seq, AiTask *tasks, int count, Dice *dice)
{
    *seq = (AiSequence){ .tasks = tasks,
                         .count = (uint8_t)count,
                         .last = AI_NONE,
                         .keeps = AI_NONE,
                         .wander = { .allowed = seq->wander.allowed,
                                     .allowed_max = seq->wander.allowed_max } };
    for (int i = 0; i < count; i++) {
        AiPackage p = tasks[i].what;
        make_task(&tasks[i], &p, dice);
    }
    begin(seq);
}

void ai_sequence_give(AiSequence *seq, const AiPackage *package, Dice *dice)
{
    AiPackage p = *package; /* it may be one of the tasks' own */
    make_task(&seq->tasks[0], &p, dice);
    seq->count = 1;
    seq->keeps = AI_NONE;
    begin(seq);
}

/* The first task is over: to the back if it repeats, else gone. */
static void end(AiSequence *seq, Dice *dice)
{
    AiTask t = seq->tasks[0];
    const int left = seq->count - 1;
    for (int i = 0; i < left; i++)
        seq->tasks[i] = seq->tasks[i + 1];
    if (t.what.repeats) {
        t.turn_checks = seq->walk.turn_checks;
        t.reaction = ai_reaction_start(dice); /* AiPackage::reset */
        seq->tasks[left] = t;
    } else {
        seq->count--;
    }
    begin(seq);
}

void ai_sequence_avoid(AiSequence *seq, V3 door, const void *cell, uint32_t index)
{
    if (seq->avoid.on)
        return;
    seq->avoid =
        (AiAvoid){ .on = true, .left = AVOIDS_FOR, .door = door, .cell = cell, .index = index };
    seq->keeps = AI_NONE; /* AiSequence::stack resets what the others keep */
}

/* AiAvoidDoor::execute. True once it's out of the way. */
static bool avoid_step(AiAvoid *v, const AiStep *s)
{
    const V3 at = s->body->position;
    if (v->left == AVOIDS_FOR)
        v->last = at;
    v->left -= s->dt;
    if (v->left < 0.0f) {
        const float x = at.x - v->last.x, y = at.y - v->last.y, z = at.z - v->last.z;
        if (!(x * x + y * y + z * z < AVOIDED * AVOIDED))
            return true;
        v->way = (uint8_t)dice_roll(s->world->dice, WAYS);
        v->left = AVOIDS_FOR;
    }
    if (!s->world->turns(s->world->ctx, v->cell, v->index))
        return true; /* Door is no longer opening */
    s->orders->run = true;
    /* Turn away from the door and move when turn completed */
    const float away =
        atan2f(at.x - v->door.x, at.y - v->door.y) + 2.0f * (float)M_PI / WAYS * v->way;
    s->orders->forward = ai_turn_to(s, away, TURNED) ? 1.0f : 0.0f;
    return false;
}

/* The kind's own step, with what it keeps from step to step. */
static bool step(AiSequence *seq, const AiStep *s)
{
    const int8_t kind = s->task->what.kind;
    if ((kind == AI_WANDER || kind == AI_FOLLOW) && seq->keeps != kind) {
        seq->keeps = kind;
        if (kind == AI_WANDER)
            wander_init(&seq->wander, s->world->dice);
        else
            seq->follow = (Follow){ 0 };
    }
    switch ((AiKind)kind) {
    case AI_WANDER: return wander_step(&seq->wander, s);
    case AI_TRAVEL: return travel_step(s);
    case AI_ESCORT: return escort_step(s);
    case AI_FOLLOW: return follow_step(&seq->follow, s);
    case AI_ACTIVATE:
    case AI_NONE: break;
    }
    return true; /* AiActivate, with nothing to activate */
}

/* getDestination, of what it does now. False: nowhere. */
static bool destination(const AiSequence *seq, const AiWorld *world, V3 *to)
{
    if (!seq->count)
        return false;
    AiTask *t = &seq->tasks[0];
    AiOther other;
    switch ((AiKind)t->what.kind) {
    case AI_WANDER: *to = seq->wander.destination; return seq->wander.has_destination;
    case AI_TRAVEL:
    case AI_ESCORT: *to = t->what.to; return true;
    case AI_FOLLOW:
        if (!world->find(world->ctx, t, &other))
            return false;
        *to = other.at;
        return true;
    default: return false;
    }
}

/* AiSequence::execute. False: it made way for a door, or has nothing to do. */
static bool execute(AiSequence *seq, const AiStep *s, bool far)
{
    if (seq->avoid.on) {
        if (far)
            return false;
        if (avoid_step(&seq->avoid, s))
            seq->avoid.on = false;
        else
            seq->done = false;
        return false;
    }
    if (!s->task) {
        seq->last = AI_NONE;
        return false;
    }
    if (far && s->task->what.kind != AI_TRAVEL)
        return false;
    seq->last = s->task->what.kind;
    seq->done = step(seq, s);
    if (seq->done)
        end(seq, s->world->dice);
    return true;
}

/* Those who follow or lead someone, or run from a door, don't greet. */
static bool may_greet(const AiSequence *seq)
{
    const int8_t kind = seq->count ? seq->tasks[0].what.kind : AI_NONE;
    return !seq->avoid.on && (kind == AI_WANDER || kind == AI_TRAVEL || kind == AI_NONE);
}

void ai_sequence_step(AiSequence *seq, const AiWorld *world, const AiBody *body, bool far, float dt,
                      AiOrders *orders)
{
    *orders = (AiOrders){ .run = body->runs };
    const AiStep s = { .world = world,
                       .body = body,
                       .task = seq->count ? &seq->tasks[0] : NULL,
                       .walk = &seq->walk,
                       .dt = dt,
                       .orders = orders,
                       .greets = seq->greeting.state == GREETING_NOW };
    const bool did = execute(seq, &s, far);
    if (far)
        return;
    greeting_step(&seq->greeting, &s, may_greet(seq));
    V3 to;
    if (did && (orders->side != 0.0f || orders->forward != 0.0f) && destination(seq, world, &to))
        ai_slow_near(body, to, orders);
}

const AiTask *ai_sequence_now(const AiSequence *seq)
{
    return seq->count ? &seq->tasks[0] : NULL;
}

AiTask *ai_sequence_follows(const AiSequence *seq)
{
    for (int i = 0; i < seq->count; i++) {
        if (seq->tasks[i].what.kind == AI_FOLLOW)
            return &seq->tasks[i];
        if (seq->tasks[i].what.kind != AI_WANDER)
            break;
    }
    return NULL;
}

void ai_sequence_forget(AiSequence *seq, const PathGrid *grid)
{
    pathwalk_forget(&seq->walk, grid);
    wander_forget(&seq->wander, grid);
}

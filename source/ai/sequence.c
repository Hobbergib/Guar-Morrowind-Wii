/* A port of OpenMW's AiSequence, as the header says, for the packages an
 * actor's record and its scripts give. Fighting, fleeing and the like come
 * with what starts them. */
#include <stddef.h>

#include "ai/sequence.h"
#include "ai/travel.h"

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
        t->number = s_followers++;
}

/* The first task's turn begins. */
static void begin(AiSequence *seq)
{
    if (!seq->count)
        return;
    const AiTask *t = &seq->tasks[0];
    pathwalk_init(&seq->walk, t->reaction, t->what.kind != AI_WANDER);
    seq->walk.turn_checks = t->turn_checks;
}

void ai_sequence_init(AiSequence *seq, AiTask *tasks, int count, Dice *dice)
{
    *seq = (AiSequence){
        .tasks = tasks, .count = (uint8_t)count, .last = AI_NONE, .keeps = AI_NONE
    };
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

void ai_sequence_step(AiSequence *seq, const AiWorld *world, const AiBody *body, bool far,
                      float dt, AiOrders *orders)
{
    *orders = (AiOrders){ .run = body->runs };
    if (!seq->count) {
        seq->last = AI_NONE;
        return;
    }
    AiTask *t = &seq->tasks[0];
    if (far && t->what.kind != AI_TRAVEL)
        return;
    seq->last = t->what.kind;
    const AiStep s = { .world = world,
                       .body = body,
                       .task = t,
                       .walk = &seq->walk,
                       .dt = dt,
                       .orders = orders };
    seq->done = step(seq, &s);
    if (seq->done)
        end(seq, world->dice);
    V3 to;
    if (!far && (orders->side != 0.0f || orders->forward != 0.0f) && destination(seq, world, &to))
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

/* A port of OpenMW's AiFollow, as the header says. The comments are OpenMW's
 * where they explain a step. Left out until magic needs it: those who follow
 * for ever, summoned or commanded. */
#include <math.h>

#include "ai/follow.h"

#define KEEPS         64   /* units between its size and theirs */
#define OTHERS_KEEP   128  /* more, for all but the first who follows */
#define SPOTS         384  /* more than it keeps: it has to be this near to begin */
#define LOOKS_EVERY   0.5f /* seconds */
#define THRESHOLD     30   /* to avoid constant switching between moving/stopping */
#define RUNS_BEYOND   450.0f
#define WALKS_WITHIN  325.0f
#define TURNS_BEYOND  ((float)M_PI / 4.0f)
#define TURNED_WITHIN ((float)M_PI / 360.0f) /* zTurn's: half a degree */

static float length2(V3 a, V3 b)
{
    float x = b.x - a.x, y = b.y - a.y, z = b.z - a.z;
    return x * x + y * y + z * z;
}

/* It only follows for so long, or to a place. */
static bool over(const AiStep *s, int16_t keeps)
{
    const AiWorld *world = s->world;
    const AiPackage *p = &s->task->what;
    bool there = false;
    if (p->hours > 0.0f) {
        s->task->hours_left -= s->dt * world->hours_a_second;
        there = s->task->hours_left <= 0.0f;
    }
    if (!there && length2(s->body->position, p->to) < (float)(keeps * keeps))
        there = world->outside ? !p->cell[0] : world->in_cell(world->ctx, p->cell);
    if (there)
        s->task->hours_left = p->hours;
    return there;
}

bool follow_step(Follow *f, const AiStep *s)
{
    const AiWorld *world = s->world;
    const AiBody *body = s->body;
    AiOther other;
    /* Target is not here right now, wait for it to return */
    if (!world->find(world->ctx, s->task, &other))
        return false;
    if (f->turning) {
        if (ai_turn_to(s, f->yaw, TURNED_WITHIN))
            f->turning = false;
        return false;
    }
    const V3 at = body->position;
    const float far2 = length2(at, other.at);

    /* In the original engine the first follower stays closer to the player
     * than any subsequent followers. */
    float keep = 0.0f;
    if (other.followers >= 2 && !other.first)
        keep = other.widest + OTHERS_KEEP;
    keep += other.girth + KEEPS;
    keep += body->girth * 2.0f;
    int16_t keeps = (int16_t)keep;

    /* AiFollow requires the target to be in range and within sight for the
     * initial activation */
    if (!s->task->spotted) {
        f->look -= s->dt;
        if (f->look < 0.0f) {
            float range = (float)keeps + SPOTS;
            s->task->spotted = far2 < range * range && world->sees(world->ctx, &other);
            f->look = LOOKS_EVERY;
        }
    }
    if (!s->task->spotted)
        return false;
    if (over(s, keeps))
        return true;

    const int16_t within = (int16_t)(f->moving ? keeps - THRESHOLD : keeps + THRESHOLD);
    if (far2 <= (float)(within * within)) {
        float yaw = atan2f(other.at.x - at.x, other.at.y - at.y);
        if (!ai_turn_to(s, yaw, TURNS_BEYOND)) {
            f->yaw = yaw;
            f->turning = true;
        }
        return false;
    }
    f->moving = !pathwalk_go(s, other.at, (float)keeps);
    if (f->moving) {
        if (far2 > RUNS_BEYOND * RUNS_BEYOND)
            s->orders->run = true;
        else if (far2 < WALKS_WITHIN * WALKS_WITHIN)
            s->orders->run = false; /* between the two it goes on as it does, not to flip */
    }
    return false;
}

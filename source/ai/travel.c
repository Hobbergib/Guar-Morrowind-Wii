/* Ports of OpenMW's AiTravel and AiEscort, as the header says. The comments
 * are OpenMW's where they explain a step. */
#include <math.h>

#include "ai/travel.h"

/* isWithinMaxRange: nobody sets out for a place farther off. "Anything else
 * will break shoddily-written content." */
#define FARTHEST    7168.0f
#define NEAR_ENOUGH 64.0f
#define WAITS_IDLE  3 /* "idle3" */
/* How much farther than its size the one it leads may be: walking, and once
 * it waits. */
#define WALKS_WITHIN 450.0f
#define WAITS_WITHIN 250.0f

bool travel_step(const AiStep *s)
{
    const AiBody *body = s->body;
    const V3 at = body->position, to = s->task->what.to;
    const float x = to.x - at.x, y = to.y - at.y, z = to.z - at.z;
    if (s->greets)
        return false;
    s->orders->run = false;
    if (!(x * x + y * y + z * z <= FARTHEST * FARTHEST))
        return false;
    if (pathwalk_go(s, to, 0.0f)) {
        s->orders->forward = 0.0f;
        return true;
    }
    /* If we've been close enough to the destination for some time give up
     * like Morrowind. Even if we have entered the threshold, we might have
     * been pushed away: reset the timer if we're currently too far. */
    if (sqrtf(x * x + y * y) - body->height > fmaxf(NEAR_ENOUGH, ai_speed(s) * s->dt)) {
        s->task->left = TRAVEL_LEFT;
        return false;
    }
    s->task->left -= s->dt;
    if (s->task->left > 0.0f)
        return false;
    s->orders->forward = 0.0f;
    return true;
}

bool escort_step(const AiStep *s)
{
    AiTask *t = s->task;
    const AiPackage *p = &t->what;
    const AiWorld *world = s->world;
    const AiBody *body = s->body;
    if (p->hours > 0.0f) {
        t->hours_left -= s->dt * world->hours_a_second;
        if (t->hours_left <= 0.0f) {
            t->hours_left = p->hours;
            return true;
        }
    }
    if (p->cell[0] && !world->in_cell(world->ctx, p->cell))
        return false; /* not in the correct cell: rely on the player to go back through a door */

    s->orders->run = false;
    const float size = fmaxf(body->half_x, fmaxf(body->half_y, body->height));
    AiOther other;
    if (world->find(world->ctx, t, &other)) {
        const V3 at = body->position;
        const float x = other.at.x - at.x, y = other.at.y - at.y, z = other.at.z - at.z;
        if (x * x + y * y + z * z <= t->behind * t->behind) {
            /* The game's editor makes packages without a place too. */
            if (p->to.x == AI_NOWHERE || p->to.y == AI_NOWHERE)
                return true;
            if (p->to.z == AI_NOWHERE)
                return p->cell[0] || !world->in_square(world->ctx, p->to.x, p->to.y);
            if (pathwalk_go(s, p->to, size)) {
                t->hours_left = p->hours;
                return true;
            }
            t->behind = size + WALKS_WITHIN;
            return false;
        }
    }
    /* Stop moving if the player is too far away. */
    s->orders->idle = WAITS_IDLE;
    s->orders->forward = 0.0f;
    t->behind = size + WAITS_WITHIN;
    return false;
}

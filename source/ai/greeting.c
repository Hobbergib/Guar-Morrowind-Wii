/* A port of OpenMW's Actors::updateGreetingState and turnActorToFacePlayer,
 * as the header says. The comments are OpenMW's where they explain a step.
 * Left out: a player who's dead, hidden by magic or sneaking (Guar's can't
 * be yet), and the setting for smooth movement (off in OpenMW). */
#include <math.h>

#include "ai/greeting.h"

#define LOOKS_EVERY   0.25f                   /* sUpdateHelloInterval, seconds */
#define FRAME         (1.0f / 60.0f)          /* OpenMW's steps, seconds */
#define SEEN          2                       /* initialDelay: looks */
#define TURNED_WITHIN ((float)M_PI * 5 / 180) /* 5 degrees */
#define PLAYS         2                       /* "idle2" */

/* How many looks are due: as many a second, however long the steps. (With a
 * step a frame it begins from 0 after each, as OpenMW does.) */
static int looks_due(Greeting *g, float dt)
{
    int due = g->clock <= 0.0f; /* the first */
    if (g->clock >= LOOKS_EVERY) {
        due = (int)(g->clock / LOOKS_EVERY);
        g->clock = dt > 1.5f * FRAME ? g->clock - LOOKS_EVERY * (float)due : 0.0f;
    }
    g->clock += dt;
    return due;
}

/* turnActorToFacePlayer. */
static void face_player(Greeting *g, const AiStep *s, float x, float y)
{
    s->orders->side = s->orders->forward = 0.0f;
    if (g->turning)
        return;
    g->yaw = atan2f(x, y);
    g->turning = true;
}

void greeting_step(Greeting *g, const AiStep *s, bool may)
{
    const AiWorld *world = s->world;
    const AiBody *body = s->body;
    const int due = looks_due(g, s->dt);
    if (!may || body->swims) {
        g->turning = false;
        g->looks = 0;
        g->state = GREETING_NONE;
        return;
    }
    /* Morrowind plays idle2 non-stop when the actor is greeting the player.
     * It should finish naturally when the greeting ends. (One that its package
     * has just asked for comes first.) */
    if (g->state == GREETING_NOW && body->idle != PLAYS && !s->orders->idle)
        s->orders->idle = PLAYS;
    if (g->turning && ai_turn_to(s, g->yaw, TURNED_WITHIN))
        g->turning = false;
    if (!due)
        return;

    const float x = world->player.x - body->position.x, y = world->player.y - body->position.y,
                z = world->player.z - body->position.z, far2 = x * x + y * y + z * z;
    if (g->state == GREETING_NONE) {
        if (world->greets_within > 0.0f && far2 <= world->greets_within * world->greets_within &&
            world->sees(world->ctx, &(AiOther){ .at = world->player }))
            g->looks += due;
        if (g->looks >= SEEN) {
            g->state = GREETING_NOW;
            g->looks = 0;
        }
    }
    if (g->state == GREETING_NOW) {
        g->looks += due;
        if (g->looks <= (int)(world->greets_for / LOOKS_EVERY)) {
            face_player(g, s, x, y);
        } else {
            g->state = GREETING_DONE;
            g->looks = 0;
        }
    }
    if (g->state != GREETING_NONE && far2 >= world->greets_again * world->greets_again) {
        g->state = GREETING_NONE;
        g->looks = 0;
    }
}

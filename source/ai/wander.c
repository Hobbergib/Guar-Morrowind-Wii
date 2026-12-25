/* A port of OpenMW's AiWander, as the header says. The comments are
 * OpenMW's where they explain a step. Left out until there's something to
 * need it: going on where a fight interrupted. */
#include <float.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

#include "ai/wander.h"

#define DESTINATION_TOLERANCE 64.0f /* to prevent overcrowding */
#define MINIMUM_DISTANCE      128   /* far enough that it needs to move to get there */
#define IDLE_PLACE_SECONDS    1.5f  /* idlePositionCheckInterval */
#define DOOR_REACH            1.6f  /* of the activate distance: too near a door to idle */
#define STUCK_FRAMES          10.0f /* countBeforeReset */
#define FRAMES_A_SECOND       60.0f
#define MANUAL_ATTEMPTS       10
#define GREETS                2 /* the idle it greets the player with (ai/greeting.c) */

static float distance2(V3 a, V3 b)
{
    float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return x * x + y * y + z * z;
}

static void set_state(Wander *w, WanderState state, bool manual)
{
    w->state = (uint8_t)state;
    w->manual = manual;
}

V3 wander_place(const Wander *w, uint16_t place)
{
    const PathGrid *grid = w->grid;
    if (place == WANDER_START || !grid)
        return w->start;
    if (!(place & WANDER_PARTWAY))
        return pathgrid_point(grid, place);
    /* addPositionBetweenPathgridPoints */
    V3 from = pathgrid_point(grid, w->only);
    V3 to = pathgrid_point(grid, grid->links[grid->points[w->only].first + (place & 0x7FFF)]);
    V3 d = { to.x - from.x, to.y - from.y, to.z - from.z };
    float length = sqrtf(d.x * d.x + d.y * d.y + d.z * d.z);
    int half = w->distance / 2;
    int far = half > MINIMUM_DISTANCE ? half : MINIMUM_DISTANCE;
    /* must not travel longer than distance between waypoints or NPC goes
     * past waypoint */
    if (far > (int)length)
        far = (int)length;
    float by = length > 0.0f ? 1.0f / length : 1.0f;
    float along = (float)far;
    return (V3){ from.x + d.x * by * along, from.y + d.y * by * along, from.z + d.z * by * along };
}

/* The grid points within the package's distance of where it began that can
 * be reached from the nearest one: how many, into places if there's room. */
static int grid_places(const PathGrid *g, int distance, V3 start, uint16_t *places, int max)
{
    if (!g || g->count < 2 || distance <= 0)
        return 0;
    int part = g->points[pathgrid_closest(g, start)].part;
    float x = start.x - (float)g->corner[0], y = start.y - (float)g->corner[1];
    float reach2 = (float)((uint32_t)distance * (uint32_t)distance);
    int count = 0;
    for (int i = 0; i < g->count; i++) {
        const int32_t *at = g->points[i].pos;
        V3 here = { x, y, start.z }, point = { (float)at[0], (float)at[1], (float)at[2] };
        if (g->points[i].part != part || !(distance2(here, point) <= reach2))
            continue;
        if (count < max)
            places[count] = (uint16_t)i;
        count++;
    }
    return count;
}

/* How many allowed places there are, an only point's own among them. */
static int all_places(const PathGrid *g, int distance, V3 start)
{
    uint16_t only;
    int count = grid_places(g, distance, start, &only, 1);
    return count == 1 ? 2 + g->points[only].links : count;
}

/* mAllowedPositions.erase. */
static void forget_place(Wander *w, int i)
{
    w->allowed_count--;
    memmove(&w->allowed[i], &w->allowed[i + 1], (size_t)(w->allowed_count - i) * sizeof(uint16_t));
}

/* fillAllowedPositions. */
static void populate(Wander *w, const AiStep *s)
{
    const PathGrid *g = s->world->grid;
    const AiPackage *p = &s->task->what;
    w->populate = false;
    w->allowed_count = 0;
    w->grid = g;
    w->start = s->task->home;
    w->distance = p->distance;
    /* If there is no path this actor doesn't go anywhere. In order to
     * wander, need at least two points. */
    if (!g || g->count < 2)
        w->along_grid = false;
    if (p->distance <= 0 || !w->along_grid || s->body->only_swims)
        return; /* path grids don't usually include water, so swimmers ignore them */
    int count = all_places(g, p->distance, w->start);
    if (count > w->allowed_max) {
        uint16_t *room = s->world->room(s->world->ctx, count);
        if (room) {
            w->allowed = room;
            w->allowed_max = (uint16_t)count;
        }
    }
    count = grid_places(g, p->distance, w->start, w->allowed, w->allowed_max);
    if (count > w->allowed_max)
        count = w->allowed_max;
    if (count == 1) {
        /* Where it began too, and part of the way along the point's links. */
        w->only = w->allowed[0];
        if (count < w->allowed_max)
            w->allowed[count++] = WANDER_START;
        for (int k = 0; k < g->points[w->only].links && count < w->allowed_max; k++)
            w->allowed[count++] = (uint16_t)(WANDER_PARTWAY | k);
    }
    w->allowed_count = (uint16_t)count;
    if (!count)
        return;
    /* setCurrentPositionToClosestAllowedPosition */
    float least = FLT_MAX;
    int at = 0;
    for (int i = 0; i < count; i++) {
        float d = distance2(w->start, wander_place(w, w->allowed[i]));
        if (d < least) {
            least = d;
            at = i;
        }
    }
    w->current = w->allowed[at];
    forget_place(w, at);
}

void wander_init(Wander *w, Dice *dice)
{
    *w = (Wander){ .destination = w->destination,
                   .has_destination = w->has_destination,
                   .by_grid = w->by_grid,
                   .along_grid = true,
                   .populate = true,
                   .allowed = w->allowed,
                   .allowed_max = w->allowed_max,
                   .reaction = ai_reaction_start(dice) };
}

void wander_forget(Wander *w, const PathGrid *grid)
{
    if (w->grid != grid)
        return;
    w->grid = NULL;
    w->allowed_count = 0;
    w->along_grid = w->populate = true;
}

static void stop_walking(const AiStep *s)
{
    pathwalk_clear(s->walk);
    s->orders->side = s->orders->forward = 0.0f;
}

static void complete_manual(Wander *w, const AiStep *s)
{
    stop_walking(s);
    w->has_destination = false;
    pathwalk_calm(s->walk);
    set_state(w, WANDER_IDLE, false);
}

/* getRandomIdle: 2 to 9, or 0. */
static int random_idle(const AiStep *s)
{
    Dice *dice = s->world->dice;
    if (dice_unit(dice) > s->world->idle_chance)
        return 0;
    int idle = 0;
    float most = 0.0f;
    for (int i = 0; i < 8; i++) {
        float roll = dice_unit(dice) * 100.0f;
        if (roll <= (float)s->task->what.idles[i] && roll > most) {
            idle = 2 + i;
            most = roll;
        }
    }
    return idle;
}

/* checkIdle: whether it plays that idle (one just asked for only begins if no
 * other is playing). */
static bool plays(const AiStep *s, int idle)
{
    const int now = s->body->idle ? s->body->idle : s->orders->idle;
    return idle && now == idle;
}

/* onIdleStatePerFrameActions. */
static void idle_on(Wander *w, const AiStep *s)
{
    const AiWorld *world = s->world;
    const AiBody *body = s->body;
    float dt = s->dt;
    if (w->greeting) {
        if (s->greets || plays(s, GREETS))
            return;
        w->greeting = false;
        /* It walks on from here, unless the check below is due in this very
         * step: that leaves it standing. In OpenMW it seldom is, with steps
         * of a frame; a longer one counts as no more, for it to stay so. */
        dt = fminf(dt, 1.0f / FRAMES_A_SECOND);
    }
    /* Check if an idle actor is too far from all allowed positions or too
     * close to a door - if so start walking. */
    w->idle_place += dt;
    if (w->idle_place >= IDLE_PLACE_SECONDS && s->task->what.distance > 0) {
        w->idle_place = 0.0f;
        float reach = world->activate_distance * DOOR_REACH;
        bool near = false;
        for (int i = 0; i < w->allowed_count && !near; i++)
            near = distance2(body->position, wander_place(w, w->allowed[i])) < reach * reach;
        if (!near || world->door(world->ctx, body->position, body->yaw, reach)) {
            set_state(w, WANDER_MOVE, false);
            w->trim_current = false;
            return;
        }
    }
    /* Check if idle animation finished */
    if (plays(s, w->idle))
        return;
    if (pathwalk_going(s->walk))
        set_state(w, WANDER_WALK, !w->by_grid);
    else
        set_state(w, WANDER_CHOOSE, false);
}

/* onChooseActionStatePerFrameActions. */
static void choose(Wander *w, const AiStep *s)
{
    if (ai_speed(s) > 0.0f)
        return; /* wait until fully stopped */
    int idle = random_idle(s);
    w->idle = (uint8_t)idle;
    if (!idle && s->task->what.distance > 0) {
        set_state(w, WANDER_MOVE, false);
        return;
    }
    uint16_t bit = (uint16_t)(1u << idle);
    if (idle && !(w->bad_idles & bit)) {
        if (!(s->body->idles & bit)) {
            w->bad_idles |= bit;
            return; /* another choice */
        }
        s->orders->idle = (uint8_t)idle;
    }
    set_state(w, WANDER_IDLE, false);
}

/* trimAllowedPositions: the places on the way beyond its next step. */
static void trim_places(Wander *w, const PathWalk *walk)
{
    for (int k = walk->count - 1; k > walk->next; k--) {
        V3 point = pathwalk_step(walk, k);
        for (int i = 0; i < w->allowed_count; i++) {
            V3 place = wander_place(w, w->allowed[i]);
            if (fabsf(place.x - point.x) <= 0.5f && fabsf(place.y - point.y) <= 0.5f) {
                forget_place(w, i);
                break;
            }
        }
    }
}

/* evadeObstacles. */
static void evade(Wander *w, const AiStep *s)
{
    const AiWorld *world = s->world;
    const AiBody *body = s->body;
    if (pathwalk_evading(s->walk)) {
        /* first check if we're walking into a door */
        if (world->door(world->ctx, body->position, body->yaw, world->activate_distance)) {
            /* remove allowed points then select another random destination */
            w->trim_current = true;
            trim_places(w, s->walk);
            pathwalk_calm(s->walk);
            stop_walking(s);
            w->has_destination = false;
            set_state(w, WANDER_MOVE, false);
        }
        w->stuck += s->dt * FRAMES_A_SECOND;
    }
    /* if stuck for sufficiently long, act like current location was the
     * destination */
    if (w->stuck >= (body->only_swims || body->only_flies ? 1.0f : STUCK_FRAMES)) {
        pathwalk_calm(s->walk);
        stop_walking(s);
        w->has_destination = false;
        set_state(w, WANDER_CHOOSE, false);
        w->stuck = 0.0f;
    }
}

/* doPerFrameActionsForState. */
static void act(Wander *w, const AiStep *s)
{
    /* Attempt to fast forward to the next state instead of remaining in an
     * intermediate state for a frame */
    for (int i = 0; i < 2; i++) {
        switch ((WanderState)w->state) {
        case WANDER_IDLE:
            idle_on(w, s);
            if (w->state != WANDER_CHOOSE)
                return;
            break;
        case WANDER_CHOOSE:
            choose(w, s);
            if (w->state != WANDER_IDLE)
                return;
            break;
        case WANDER_WALK:
            if (!pathwalk_going(s->walk) ||
                pathwalk_go(s, pathwalk_end(s->walk), DESTINATION_TOLERANCE)) {
                stop_walking(s);
                w->has_destination = false;
                set_state(w, WANDER_CHOOSE, false);
            } else {
                evade(w, s);
            }
            return;
        case WANDER_MOVE: return; /* it decides where at its next reaction */
        }
    }
}

/* isDestinationHidden, or isAreaOccupiedByOtherActor. */
static bool place_taken(const AiStep *s, V3 place)
{
    const AiWorld *world = s->world;
    const AiBody *body = s->body;
    const V3 at = body->position;
    V3 d = { place.x - at.x, place.y - at.y, place.z - at.z }, to = place;
    float length = sqrtf(d.x * d.x + d.y * d.y + d.z * d.z), reach = body->agent_reach;
    float by = length > 0.0f ? 1.0f / length : 1.0f;
    if (!body->only_swims && !body->only_flies)
        to.z += body->agent_height;
    to.x += d.x * by * reach;
    to.y += d.y * by * reach;
    to.z += d.z * by * reach;
    return world->blocked(world->ctx, at, to, AI_RAY_ALL) ||
           world->occupied(world->ctx, place, 2.0f * body->agent_reach);
}

/* getRandomPointAround: a place this far from where it began, any way; the
 * sums are OpenSceneGraph's (a quaternion's matrix), to round as OpenMW's. */
static V3 random_place(V3 home, Dice *dice, float far)
{
    double half = 0.5 * (double)(dice_unit(dice) * 2.0f * (float)M_PI);
    double s = sin(half), c = cos(half), length2 = s * s + c * c;
    double s2 = (length2 != 1.0 ? 2.0 / length2 : 2.0) * s;
    float east = (float)(1.0 - s * s2), north = (float)(c * s2);
    return (V3){ home.x + east * far, home.y + north * far, home.z };
}

/* wanderNearStart, without a navigation mesh. */
static void wander_near_start(Wander *w, const AiStep *s)
{
    const AiWorld *world = s->world;
    for (int i = 0; i < MANUAL_ATTEMPTS; i++) {
        /* Determine a random location within radius of original position */
        float radius = (0.2f + dice_unit(world->dice) * 0.8f) * (float)s->task->what.distance;
        /* It's where it goes to, whether or not it can: for one that was on
         * its way when it greeted the player. */
        const V3 to = w->destination = random_place(s->task->home, world->dice, radius);
        /* Check if land creature will walk onto water */
        if (!s->body->only_swims && world->wet(world->ctx, to))
            continue;
        if (place_taken(s, to))
            continue;
        w->has_destination = true;
        w->by_grid = false;
        pathwalk_straight(s->walk, to);
        set_state(w, WANDER_WALK, true);
        return;
    }
}

/* setPathToAnAllowedPosition. */
static void go_somewhere(Wander *w, const AiStep *s)
{
    const V3 at = s->body->position;
    const PathGrid *g = s->world->grid;
    int i = (int)dice_roll(s->world->dice, w->allowed_count);
    if (!g || g->count < 2) {
        w->allowed_count = 0;
        return;
    }
    uint16_t place = w->allowed[i];
    V3 to = wander_place(w, place);
    forget_place(w, i);
    /* Choose a different position and delete this one from possible
     * positions because it is unreachable */
    if (g->points[pathgrid_closest(g, at)].part != g->points[pathgrid_closest(g, to)].part)
        return;
    pathwalk_build(s->walk, s->world, at, to);
    w->destination = to;
    w->has_destination = true;
    w->by_grid = true;
    /* Remove this position as an option and add back the previously used
     * position (stops NPC from picking the same position) */
    if (w->trim_current && w->allowed_count > 1)
        w->trim_current = false;
    else
        w->allowed[w->allowed_count++] = w->current;
    w->current = place;
    set_state(w, WANDER_WALK, false);
}

/* reactionTimeActions. True when its hours are over. */
static bool react(Wander *w, const AiStep *s)
{
    const AiPackage *p = &s->task->what;
    const AiWorld *world = s->world;
    if (p->hours > 0.0f && s->task->hours_left <= 0.0f) {
        stop_walking(s);
        w->has_destination = false;
        s->task->hours_left = p->hours; /* so it can be used again */
        return true;
    }
    if (!s->task->has_home) {
        s->task->home = s->body->position;
        s->task->has_home = true;
    }
    if (w->populate)
        populate(w, s);

    if (s->body->by_z && p->distance > 0) {
        /* Typically want to idle for a short time before the next wander */
        if (dice_roll(world->dice, 100) >= 92 && w->state != WANDER_WALK)
            wander_near_start(w, s);
        w->along_grid = false;
    } else if (!w->allowed_count && p->distance > 0 && !w->manual) {
        /* The package has a wander distance but no path grid is available:
         * randomly idle or wander near spawn point */
        if (dice_roll(world->dice, 100) >= 96)
            wander_near_start(w, s);
        else
            set_state(w, WANDER_IDLE, false);
    } else if (!w->allowed_count && !w->manual) {
        w->along_grid = false;
    }

    /* If Wandering manually and hit an obstacle, stop */
    if (w->manual && pathwalk_evading(s->walk))
        complete_manual(w, s);

    if (w->state == WANDER_MOVE && w->along_grid) {
        /* Construct a new path if there isn't one */
        if (!pathwalk_going(s->walk) && w->allowed_count)
            go_somewhere(w, s);
    } else if (w->manual && s->walk->constructed && s->walk->next >= s->walk->count) {
        complete_manual(w, s);
    }
    if (w->manual && w->state == WANDER_WALK &&
        (!pathwalk_going(s->walk) || place_taken(s, pathwalk_end(s->walk))))
        complete_manual(w, s);
    return false;
}

bool wander_step(Wander *w, const AiStep *s)
{
    s->task->hours_left -= s->dt * s->world->hours_a_second;
    s->orders->run = false;
    /* The greeting temporarily interrupts wandering until it and its forced
     * animation are finished */
    if (!w->greeting && s->greets) {
        w->greeting = true;
        if (w->state == WANDER_WALK)
            pathwalk_calm(s->walk);
        set_state(w, WANDER_IDLE, false);
    }
    act(w, s);
    bool over = false;
    for (int due = ai_reactions(&w->reaction, s->dt, s->world->dice); due > 0 && !over; due--)
        over = react(w, s);
    return over;
}

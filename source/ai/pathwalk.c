/* A port of OpenMW's AiPackage::pathTo and what it uses, as the header says.
 * The comments are OpenMW's where they explain a step. */
#include <math.h>
#include <stddef.h>

#include "ai/pathwalk.h"

#define REACTION_TIME      0.25f /* AI_REACTION_TIME, seconds */
#define REACTION_DEVIATION 0.1f
#define FRAME              (1.0f / 60.0f)
#define MIN_TOLERANCE      1.0f /* units */
#define DEFAULT_TOLERANCE  32.0f
#define TURN_SPEED         ((float)M_PI * 5.0f) /* 15 degrees a frame at 60: radians a second */
#define TURN_BASE_SPEED    200.0f
#define TURN_EPSILON       ((float)M_PI / 360.0f) /* half a degree */
#define DECELERATE         512.0f
#define DOOR_LIFT          16.0f   /* path points can be in other objects: rays go over them */
#define LONGEST_WAY        8192.0f /* buildLimitedPath: a cell's size at a time */

/* obstacle.cpp's */
#define SAME_SPOT         0.5f
#define SAME_SPOT_SECONDS 1.5f
#define EVADE_SECONDS     1.0f
/* Of its evade directions OpenMW always takes the last, left and forward:
 * it works out the next one but doesn't keep it. */
#define EVADE_SIDE    (-1.0f)
#define EVADE_FORWARD 1.0f

enum { INITIAL, NORMAL, CHECK_STUCK, EVADE };

static V3 sub(V3 a, V3 b)
{
    return (V3){ a.x - b.x, a.y - b.y, a.z - b.z };
}

static float dot(V3 a, V3 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static float distance(V3 a, V3 b)
{
    V3 d = sub(a, b);
    return sqrtf(dot(d, d));
}

static float ground_distance2(V3 a, V3 b)
{
    float x = a.x - b.x, y = a.y - b.y;
    return x * x + y * y;
}

bool ai_faces_door(V3 at, float yaw, V3 door, float reach)
{
    float x = door.x - at.x, y = door.y - at.y;
    float length2 = x * x + y * y;
    if (length2 > reach * reach)
        return false;
    float length = sqrtf(length2);
    float along = length > 0.0f ? (sinf(yaw) * x + cosf(yaw) * y) / length : 0.0f;
    return !(acosf(along) > M_PI / 3.0); /* right on it counts, as there (no angle at all) */
}

bool ai_near_edge(V3 at, int cell_x, int cell_y)
{
    const float cell = 8192.0f, from_edge = 200.0f;
    float x = at.x - (float)(cell_x * 8192), y = at.y - (float)(cell_y * 8192);
    float least = -cell + from_edge, most = 2.0f * cell - from_edge;
    return x < least || most < x || y < least || most < y;
}

bool ai_over_water(float z, float ground, float water)
{
    float left = 1000.0f;
    if (ground <= z && z - ground < left)
        left = z - ground;
    if (water <= z && z - water < left)
        left = z - water;
    return z - left - 1.0f < water;
}

void ai_reaction_start(float *left, Dice *dice)
{
    *left = dice_deviate(dice, 0.0f, REACTION_DEVIATION);
}

int ai_reactions(float *left, float dt, Dice *dice)
{
    int count = 0;
    while (dt > 0.0f) {
        float frame = dt < 1.5f * FRAME ? dt : FRAME;
        dt -= frame;
        if (*left > 0.0f) {
            *left -= frame;
        } else {
            *left = dice_deviate(dice, REACTION_TIME, REACTION_DEVIATION);
            count++;
        }
    }
    return count;
}

/* ObstacleCheck::update. */
static void check_obstacle(ObstacleCheck *o, const AiBody *body, V3 destination, float dt)
{
    const V3 position = body->position;
    if (o->state == INITIAL) {
        o->state = NORMAL;
        o->seconds = 0.0f;
        o->previous = position;
        o->initial_distance = distance(destination, position);
        o->destination = destination;
        return;
    }
    if (o->state != EVADE) {
        const V3 *to = &o->destination;
        if (to->x != destination.x || to->y != destination.y || to->z != destination.z) {
            o->initial_distance = distance(destination, o->previous);
            o->destination = destination;
        }
        float same_spot = SAME_SPOT * body->speed * dt;
        float now = distance(destination, position);
        float moved = distance(destination, o->previous) - now;
        float moved_in_all = o->initial_distance - now;
        o->previous = position;
        if (moved >= same_spot && moved_in_all >= same_spot) {
            o->state = NORMAL;
            o->seconds = 0.0f;
            return;
        }
        if (o->state == NORMAL) {
            o->state = CHECK_STUCK;
            o->seconds = dt;
            o->initial_distance = now;
            return;
        }
        o->seconds += dt;
        if (o->seconds >= SAME_SPOT_SECONDS) {
            o->state = EVADE;
            o->seconds = 0.0f;
        }
        return;
    }
    o->seconds += dt;
    if (o->seconds >= EVADE_SECONDS) {
        /* tried to evade, assume all is ok and start again */
        o->state = NORMAL;
        o->seconds = 0.0f;
        o->previous = position;
    }
}

void pathwalk_init(PathWalk *w, Dice *dice)
{
    *w = (PathWalk){ .constructed = false };
    ai_reaction_start(&w->reaction, dice);
}

void pathwalk_clear(PathWalk *w)
{
    w->constructed = w->planned = false;
    w->next = w->count = 0;
}

bool pathwalk_going(const PathWalk *w)
{
    return w->constructed && w->next < w->count;
}

bool pathwalk_evading(const PathWalk *w)
{
    return w->obstacle.state == EVADE;
}

void pathwalk_calm(PathWalk *w)
{
    w->obstacle.state = INITIAL;
}

V3 pathwalk_step(const PathWalk *w, const PathGrid *grid, int step)
{
    uint16_t at = w->steps[step];
    return at == PATHWALK_GOAL || !grid ? w->goal : pathgrid_point(grid, at);
}

void pathwalk_straight(PathWalk *w, V3 goal)
{
    w->goal = goal;
    w->steps[0] = PATHWALK_GOAL;
    w->next = 0;
    w->count = 1;
    w->constructed = true;
    w->planned = false;
}

/* buildPathByPathgridImpl. */
void pathwalk_build(PathWalk *w, const AiWorld *world, V3 from, V3 goal)
{
    const PathGrid *g = world->grid;
    pathwalk_straight(w, goal);
    w->planned = true;
    if (!g)
        return; /* just go there and let physics take care of any blockages */
    int start = pathgrid_closest(g, from);
    bool closest;
    int end = pathgrid_closest_reachable(g, goal, start, &closest);
    V3 start_at = pathgrid_point(g, start), end_at = pathgrid_point(g, end);

    /* If it's shorter to go from start to end than from either to its
     * nearest point, just go from start to end. */
    V3 all = sub(goal, from), first = sub(start_at, from), last = sub(end_at, goal);
    if (dot(all, all) < dot(first, first) || dot(all, all) < dot(last, last))
        return;

    int count = pathgrid_search(g, start, end, w->steps, PATHWALK_MAX);
    if (count > PATHWALK_MAX - 1) { /* longer than it can keep: it gets there in goes */
        w->count = PATHWALK_MAX;
        return;
    }
    /* If the nearest point is in the opposite direction from the second,
     * leave it out: especially useful for wandering actors. */
    if (count > 1) {
        V3 second = pathgrid_point(g, w->steps[1]);
        if (dot(sub(second, start_at), sub(from, start_at)) > 0.0f) {
            V3 a = { from.x, from.y, from.z + DOOR_LIFT };
            V3 b = { second.x, second.y, second.z + DOOR_LIFT };
            if (!world->blocked(world->ctx, a, b, AI_RAY_THINGS))
                w->next = 1;
        }
    }
    /* The goal itself, unless there's a nearer point it can't be reached
     * from. */
    if (closest)
        w->steps[count++] = PATHWALK_GOAL;
    w->count = (uint8_t)count;
}

/* getAngularVelocity: radians a second. */
static float turn_speed(float speed)
{
    return TURN_SPEED * fmaxf(speed / TURN_BASE_SPEED, 1.0f);
}

/* smoothTurn: this step's part of a turn from one angle to another. */
static float turn_part(float from, float to, float limit)
{
    double turns = (double)(to - from) / (2.0 * M_PI) + 0.5;
    float turn = (float)((turns - floor(turns) - 0.5) * 2.0 * M_PI);
    if (fabsf(turn) < TURN_EPSILON)
        return 0.0f; /* the turning animation moves it slightly: no jerking to and fro */
    return turn > limit ? limit : turn < -limit ? -limit : turn;
}

/* Turns towards a place, up and down too (which only those that swim or fly
 * go by), as fast as it turns: getZAngleToDir, getXAngleToDir. */
static void face(const AiBody *body, V3 place, float dt, AiOrders *orders)
{
    V3 way = sub(place, body->position);
    float limit = turn_speed(body->max_speed) * dt, far = sqrtf(dot(way, way));
    orders->turn = turn_part(body->yaw, atan2f(way.x, way.y), limit);
    orders->tilt = turn_part(body->pitch, far != 0.0f ? -asinf(way.z / far) : 0.0f, limit);
}

/* PathFinder::update: drops the steps it has got to. */
static void drop_reached(PathWalk *w, const PathGrid *grid, const AiBody *body, float tolerance)
{
    V3 at = body->position;
    while (w->count - w->next > 1 &&
           ground_distance2(pathwalk_step(w, grid, w->next), at) < tolerance * tolerance)
        w->next++;
    if (w->count - w->next == 1) {
        V3 last = pathwalk_step(w, grid, w->next), d = sub(last, at);
        float left = body->by_z ? dot(d, d) : ground_distance2(last, at);
        if (left < DEFAULT_TOLERANCE * DEFAULT_TOLERANCE)
            w->next++;
    }
}

/* isReachableRotatingOnTheRun: the circle it walks in when it turns as fast
 * as it can doesn't leave the point inside, for it to go round for ever. */
static bool reachable_turning(const AiBody *body, V3 point)
{
    float speed = body->max_speed;
    speed += speed * 0.1f; /* 10% real speed inaccuracy */
    float radius = speed / turn_speed(speed);
    const V3 at = body->position;
    V3 side = { cosf(body->yaw) * radius, -sinf(body->yaw) * radius, 0.0f };
    V3 left = { at.x - side.x, at.y - side.y, at.z },
       right = { at.x + side.x, at.y + side.y, at.z };
    V3 a = sub(left, point), b = sub(right, point);
    float nearest = fminf(dot(a, a), dot(b, b));
    return radius <= sqrtf(nearest);
}

/* The step is another place than the goal: getPathDistance over limit. */
static bool far_apart(const AiBody *body, V3 a, V3 b, float limit)
{
    if (fabsf(a.z - b.z) > 2.0f * body->height || body->by_z)
        return distance(a, b) > limit;
    return sqrtf(ground_distance2(a, b)) > limit;
}

/* What it does at each look round: tries to go straight, in the air or in
 * water, else plans its way if it has none (or a straight one). OpenMW opens
 * doors here too, for packages that do. */
static void look_round(PathWalk *w, const AiWorld *world, const AiBody *body, V3 goal)
{
    bool was = w->shortcut;
    w->shortcut = body->by_z && !world->blocked(world->ctx, body->position, goal, AI_RAY_DOORS);
    if (w->shortcut) {
        pathwalk_straight(w, goal);
        return;
    }
    bool here = pathwalk_going(w) &&
                !far_apart(body, pathwalk_step(w, world->grid, w->count - 1), goal, 10.0f);
    if (!was && here && w->planned)
        return;
    V3 to = goal, way = sub(goal, body->position); /* buildLimitedPath */
    float far = sqrtf(dot(way, way));
    if (far > LONGEST_WAY) {
        to.x = body->position.x + way.x * LONGEST_WAY / far;
        to.y = body->position.y + way.y * LONGEST_WAY / far;
        to.z = body->position.z + way.z * LONGEST_WAY / far;
    }
    pathwalk_build(w, world, body->position, to);
    w->turn_checks = 3;
    /* The way ends far from the goal: then on to it, to try to get there. */
    if (distance(goal, pathwalk_step(w, world->grid, w->count - 1)) > 100.0f &&
        w->steps[w->count - 1] != PATHWALK_GOAL) {
        w->goal = goal;
        if (w->count < PATHWALK_MAX)
            w->steps[w->count++] = PATHWALK_GOAL;
    }
}

bool pathwalk_go(PathWalk *w, const AiWorld *world, const AiBody *body, float tolerance, float dt,
                 AiOrders *orders)
{
    bool due = ai_reactions(&w->reaction, dt, world->dice) > 0;
    const V3 at = body->position;
    if (world->edge(world->ctx, at)) {
        orders->side = orders->forward = 0.0f;
        return false;
    }
    const V3 goal = pathwalk_step(w, world->grid, w->count - 1);
    bool reached = distance(at, goal) <= tolerance;
    if (!reached && due)
        look_round(w, world, body, goal);
    drop_reached(w, world->grid, body,
                 fmaxf(MIN_TOLERANCE,
                       2.0f * body->max_speed * dt + 1.2f * fmaxf(body->half_x, body->half_y)));
    if (reached || w->next >= w->count) {
        face(body, goal, dt, orders);
        return true;
    }
    const V3 next = pathwalk_step(w, world->grid, w->next);
    if (!w->turn_checks || reachable_turning(body, next)) {
        orders->forward = 1.0f;
        if (w->turn_checks)
            w->turn_checks--;
    }
    face(body, next, dt, orders);
    check_obstacle(&w->obstacle, body, next, dt);
    /* evadeObstacles: past a door it could open it doesn't step aside. */
    if (w->obstacle.state == EVADE &&
        !(body->opens_doors && world->door(world->ctx, at, body->yaw, world->activate_distance))) {
        orders->side = EVADE_SIDE;
        orders->forward = EVADE_FORWARD;
    }
    return false;
}

void ai_slow_near(const AiBody *body, V3 goal, AiOrders *orders)
{
    float left = distance(goal, body->position);
    if (left >= DECELERATE)
        return;
    float by = fmaxf(0.7f, 0.2f + 0.8f * left / DECELERATE);
    orders->side *= by;
    orders->forward *= by;
}

#include <math.h>
#include <stddef.h>

#include "scene/character.h"

#define TURN_HOLD       0.05f /* mTurnAnimationThreshold, seconds */
#define MAX_CYCLE_SPEED 10.0f /* "Vanilla caps the played animation speed" */
#define NPC_WALK_SPEED \
    154.064f /* the walk's, for a cycle that doesn't move (refreshMovementAnims) */
#define STRAFE_SPEED   0.75f
#define MAX_TURN_SPEED 1.5f

/* Each CharacterMove's group, on land and in water. */
static const uint8_t k_groups[][2] = {
    [CHARACTER_STILL] = { ANIM_GROUPS, ANIM_GROUPS },
    [CHARACTER_FORWARD] = { ANIM_WALK_FORWARD, ANIM_SWIM_FORWARD },
    [CHARACTER_BACK] = { ANIM_WALK_BACK, ANIM_SWIM_BACK },
    [CHARACTER_LEFT] = { ANIM_WALK_LEFT, ANIM_SWIM_LEFT },
    [CHARACTER_RIGHT] = { ANIM_WALK_RIGHT, ANIM_SWIM_RIGHT },
    [CHARACTER_TURN_LEFT] = { ANIM_TURN_LEFT, ANIM_SWIM_TURN_LEFT },
    [CHARACTER_TURN_RIGHT] = { ANIM_TURN_RIGHT, ANIM_SWIM_TURN_RIGHT },
};

static bool turning(CharacterMove move)
{
    return move == CHARACTER_TURN_LEFT || move == CHARACTER_TURN_RIGHT;
}

float character_max_speed(const CharacterKind *k, bool in_water)
{
    return k->flies ? k->fly : in_water ? k->swim : k->walk;
}

float character_speed(const Character *c, const CharacterKind *k, bool in_water)
{
    return character_max_speed(k, in_water) * c->speed_factor * (c->strafes ? STRAFE_SPEED : 1.0f);
}

/* refreshIdleAnims: the idle that shows: in water the swimming one (else
 * the idle itself, which puts a random one out), else the random one. */
static void show_idle(Character *c, const AnimSet *set)
{
    AnimGroupId group = (AnimGroupId)c->idle;
    if (c->swims) {
        bool has = animset_group(set, ANIM_IDLE_SWIM) != NULL;
        group = has ? ANIM_IDLE_SWIM : ANIM_IDLE;
        if (!has)
            c->idle = ANIM_IDLE;
    }
    if (c->play.group == group)
        return;
    if (group == ANIM_IDLE || group == ANIM_IDLE_SWIM) {
        animplay_start(&c->play, set, group, 0.0f, ANIMPLAY_FOREVER);
        return;
    }
    /* A random one, from where it has got to out of sight. */
    const GanGroup *g = animset_group(set, group);
    animplay_start(&c->play, set, group,
                   g && g->length > 0.0f ? 1.0f - c->idle_left / g->length : 0.0f, 0);
}

void character_init(Character *c, const AnimSet *set)
{
    *c = (Character){ .move = CHARACTER_STILL, .idle = ANIM_IDLE, .play.group = ANIM_GROUPS };
    show_idle(c, set);
}

bool character_play_idle(Character *c, const AnimSet *set, AnimGroupId idle)
{
    const GanGroup *g = animset_group(set, idle);
    if (!g)
        return false;
    c->idle = (uint8_t)idle;
    c->idle_left = g->length;
    if (c->move == CHARACTER_STILL && !c->swims)
        animplay_start(&c->play, set, idle, 0.0f, 0);
    return true;
}

/* The random idle hasn't got to its end: as it shows, or out of sight (a
 * swimmer's) by the time it has left. */
static bool random_idle_goes_on(const Character *c)
{
    if (c->idle == ANIM_IDLE)
        return false;
    return c->play.group == c->idle ? c->play.playing : c->idle_left > 0.0f;
}

bool character_idles(const Character *c, AnimGroupId idle)
{
    return c->idle == idle && random_idle_goes_on(c);
}

/* refreshMovementAnims, for a state other than the one it's in. */
static void start_moving(Character *c, const AnimSet *set, const CharacterKind *k,
                         CharacterMove move, bool swims)
{
    AnimGroupId group = (AnimGroupId)k_groups[move][swims];
    AnimGroupId walk = group; /* a creature's cycle's speed: no fallback for it */
    if (group != ANIM_GROUPS && !animset_group(set, group))
        group = (AnimGroupId)k_groups[move][0];
    const GanGroup *g = animset_group(set, group);
    bool moved = c->move != CHARACTER_STILL;
    if (!g) {
        /* Nothing to move with: it stands, its idle from the start if it moved. */
        c->move = CHARACTER_STILL;
        if (moved)
            c->play.group = ANIM_GROUPS;
        return;
    }
    /* The same cycle for another state goes on from where it is. */
    float from = moved && c->play.group == group ? animplay_completion(&c->play, set) : 0.0f;
    animplay_start(&c->play, set, group, from, ANIMPLAY_FOREVER);
    c->move = (uint8_t)move;
    c->cycle_moves = c->adjusts = true;
    if (k->creature && !k->flies) {
        const GanGroup *w = animset_group(set, walk);
        c->cycle_speed = w ? w->velocity : 0.0f;
        if (!(c->cycle_speed > 1.0f)) {
            c->adjusts = false;
            c->cycle_speed = 1.0f;
        }
    } else {
        c->cycle_speed = g->velocity;
        if (!(c->cycle_speed > 1.0f)) {
            c->cycle_speed = NPC_WALK_SPEED;
            c->cycle_moves = false;
        }
    }
}

void character_step(Character *c, const AnimSet *set, const CharacterKind *k,
                    const CharacterAsk *ask, bool in_water, bool on_ground, float dt,
                    float velocity[2])
{
    float x = ask->side, y = ask->forward;
    float length = sqrtf(x * x + y * y);
    c->speed_factor = length < 1.0f ? length : 1.0f;
    if (length > 0.0f) {
        x /= length;
        y /= length;
    }
    c->strafes = fabsf(x) > fabsf(y) * 2.0f;
    float speed = character_speed(c, k, in_water);
    x *= speed;
    y *= speed;

    /* What it's doing. Falling isn't walking (OpenMW plays the jump). */
    CharacterMove move = CHARACTER_STILL;
    bool falls = !on_ground && !in_water && !k->flies;
    if (falls) {
        x *= k->fall;
        y *= k->fall;
    } else {
        if (c->strafes)
            move = x > 0.0f ? CHARACTER_RIGHT : x < 0.0f ? CHARACTER_LEFT : CHARACTER_STILL;
        else if (x * x + y * y > 0.0f)
            move = y >= 0.0f ? CHARACTER_FORWARD : CHARACTER_BACK;
        else if (k->biped && ask->turn != 0.0f)
            move = ask->turn > 0.0f ? CHARACTER_TURN_RIGHT : CHARACTER_TURN_LEFT;
    }
    if (k->biped) {
        if (c->turn_hold > 0.0f)
            c->turn_hold -= dt;
        if (turning(move))
            c->turn_hold = TURN_HOLD;
        else if (move == CHARACTER_STILL && turning((CharacterMove)c->move) && c->turn_hold > 0.0f)
            move = (CharacterMove)c->move;
    }

    /* Moving puts a random idle out; one that has played makes way. */
    if (move != CHARACTER_STILL || !random_idle_goes_on(c))
        c->idle = ANIM_IDLE;

    bool changed_water = in_water != c->swims;
    c->swims = in_water;
    if (move == CHARACTER_STILL) {
        if (c->move != CHARACTER_STILL) {
            c->move = CHARACTER_STILL;
            c->play.group = ANIM_GROUPS; /* the idle from its start */
        }
    } else if (move != c->move || changed_water) {
        start_moving(c, set, k, move, in_water);
    }
    if (c->move == CHARACTER_STILL)
        show_idle(c, set);

    float scale = k->stride;
    if (turning((CharacterMove)c->move)) {
        if (dt > 0.0f) {
            float turns = fabsf(ask->turn) / dt / (float)M_PI;
            c->play.speed = turns < MAX_TURN_SPEED ? turns : MAX_TURN_SPEED;
        }
    } else if (c->move != CHARACTER_STILL && c->adjusts) {
        float by = speed / c->cycle_speed;
        c->play.speed = by < MAX_CYCLE_SPEED ? by : MAX_CYCLE_SPEED;
        /* The actor goes as fast as it should even though the cycle can't. */
        if (c->cycle_moves && by > MAX_CYCLE_SPEED)
            scale *= by / MAX_CYCLE_SPEED;
    }

    float moved[2] = { 0.0f, 0.0f };
    animplay_run(&c->play, set, dt, moved);
    if (c->idle != ANIM_IDLE)
        c->idle_left -= dt;

    bool by_cycle =
        !falls && (c->move == CHARACTER_STILL ? c->play.group != ANIM_GROUPS : c->cycle_moves);
    if (by_cycle) {
        float mx = 0.0f, my = 0.0f;
        if (dt > 0.0f) {
            mx = moved[0] / dt;
            my = moved[1] / dt;
        }
        if (speed > 0.0f && (mx != 0.0f || my != 0.0f)) {
            /* All movement is the animation's, turned to the way it means
             * to go: no group goes diagonally. */
            float cycle = 0.0f;
            if (c->move == CHARACTER_LEFT)
                cycle = (float)M_PI_2;
            else if (c->move == CHARACTER_RIGHT)
                cycle = -(float)M_PI_2;
            else if (c->move == CHARACTER_BACK)
                cycle = -(float)M_PI;
            float turn = atan2f(-x, y) - cycle;
            float s = sinf(turn), co = cosf(turn);
            float rx = mx * co - my * s;
            my = mx * s + my * co;
            mx = rx;
        }
        x = mx;
        y = my;
    }
    velocity[0] = x * scale;
    velocity[1] = y * scale;
}

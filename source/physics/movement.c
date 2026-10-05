#include <math.h>
#include <stddef.h>
#include <string.h>

#include "physics/mover.h"
#include "physics/movement.h"

/* The stick pushed less than this is let go (as the flying camera's). */
#define DEAD_PUSH 0.05f

static const struct {
    const char *name;
    size_t offset;
    float value; /* Morrowind.esm's */
} k_settings[] = {
    { "fMinWalkSpeed", offsetof(MoveSettings, min_walk_speed), 100.0f },
    { "fMaxWalkSpeed", offsetof(MoveSettings, max_walk_speed), 200.0f },
    { "fBaseRunMultiplier", offsetof(MoveSettings, base_run_multiplier), 1.75f },
    { "fAthleticsRunBonus", offsetof(MoveSettings, athletics_run_bonus), 1.0f },
    { "fJumpAcrobaticsBase", offsetof(MoveSettings, jump_acrobatics_base), 128.0f },
    { "fJumpAcroMultiplier", offsetof(MoveSettings, jump_acro_multiplier), 4.0f },
    { "fJumpEncumbranceBase", offsetof(MoveSettings, jump_encumbrance_base), 0.5f },
    { "fJumpEncumbranceMultiplier", offsetof(MoveSettings, jump_encumbrance_multiplier), 1.0f },
    { "fJumpRunMultiplier", offsetof(MoveSettings, jump_run_multiplier), 1.0f },
    { "fJumpMoveBase", offsetof(MoveSettings, jump_move_base), 0.5f },
    { "fJumpMoveMult", offsetof(MoveSettings, jump_move_multiplier), 0.5f },
    { "fFatigueBase", offsetof(MoveSettings, fatigue_base), 1.25f },
    { "fFatigueMult", offsetof(MoveSettings, fatigue_multiplier), 0.5f },
};
#define SETTING_COUNT (sizeof(k_settings) / sizeof(k_settings[0]))

void movement_defaults(MoveSettings *settings)
{
    for (size_t i = 0; i < SETTING_COUNT; i++)
        *(float *)((char *)settings + k_settings[i].offset) = k_settings[i].value;
}

bool movement_set(MoveSettings *settings, const char *name, float value)
{
    for (size_t i = 0; i < SETTING_COUNT; i++) {
        if (strcmp(k_settings[i].name, name) == 0) {
            *(float *)((char *)settings + k_settings[i].offset) = value;
            return true;
        }
    }
    return false;
}

float movement_walk_speed(const MoveSettings *s, const MoveStats *stats)
{
    float speed =
        s->min_walk_speed + 0.01f * stats->speed * (s->max_walk_speed - s->min_walk_speed);
    return fmaxf(0.0f, speed); /* times (1 - fEncumberedMoveEffect x encumbrance): none */
}

float movement_run_speed(const MoveSettings *s, const MoveStats *stats)
{
    return movement_walk_speed(s, stats) *
           (0.01f * stats->athletics * s->athletics_run_bonus + s->base_run_multiplier);
}

float movement_jump_speed(const MoveSettings *s, const MoveStats *stats, bool running)
{
    float a = stats->acrobatics, b = 0.0f;
    if (a > 50.0f) {
        b = a - 50.0f;
        a = 50.0f;
    }
    float x = s->jump_acrobatics_base + powf(a / 15.0f, s->jump_acro_multiplier);
    x += 3.0f * b * s->jump_acro_multiplier;
    x *= s->jump_encumbrance_base + s->jump_encumbrance_multiplier * 1.0f; /* unencumbered */
    if (running)
        x *= s->jump_run_multiplier;
    x *= s->fatigue_base; /* the fatigue term, full: fFatigueBase - fFatigueMult x 0 */
    x += MOVER_GRAVITY;
    return x / 3.0f;
}

V3 movement_velocity(const MoveSettings *s, const MoveStats *stats, float forward, float side,
                     float yaw, bool running, bool on_ground, bool jump)
{
    V3 v = { 0.0f, 0.0f, 0.0f };
    float push = sqrtf(forward * forward + side * side);
    float dx = 0.0f, dy = 0.0f; /* the stick's direction, in the world */
    if (push > DEAD_PUSH) {
        float f = forward / push, r = side / push;
        dx = sinf(yaw) * f + cosf(yaw) * r;
        dy = cosf(yaw) * f - sinf(yaw) * r;
        /* Actor::getCurrentSpeed: the most, times the push, less strafing. */
        float speed = (running ? movement_run_speed(s, stats) : movement_walk_speed(s, stats)) *
                      fminf(push, 1.0f);
        if (fabsf(side) > fabsf(forward) * 2.0f)
            speed *= 0.75f;
        v.x = dx * speed;
        v.y = dy * speed;
    }
    if (!on_ground) {
        float factor =
            fminf(1.0f, s->jump_move_base + s->jump_move_multiplier * stats->acrobatics / 100.0f);
        v.x *= factor;
        v.y *= factor;
    } else if (jump) {
        float z = movement_jump_speed(s, stats, running);
        if (z > 0.0f) {
            if (push > DEAD_PUSH) {
                v.x = dx * z * 0.707f;
                v.y = dy * z * 0.707f;
                v.z = z * 0.707f;
            } else {
                v.z = z;
            }
        }
    }
    return v;
}

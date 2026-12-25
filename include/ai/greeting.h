/*
 * greeting.h - greeting the player. An actor looks for them every quarter of
 * a second: seen twice running, and near enough, it stops, turns to them and
 * plays its second idle again and again for a few seconds, which is when it
 * says hello. Then it doesn't until they've been some way off. OpenMW's
 * Actors::updateGreetingState and turnActorToFacePlayer (apps/openmw/
 * mwmechanics/actors.cpp). What it says comes with the voices.
 *
 * Only those who wander, travel or have nothing to do greet, and not in the
 * water. While it does, wandering and travelling wait (AiStep.greets).
 *
 * Plain C, tested on a PC (tests/host/test_sequence.c, and beside OpenMW's
 * own code in tools/airef). Memory: part of its actor's AiSequence.
 */
#ifndef GUAR_AI_GREETING_H
#define GUAR_AI_GREETING_H

#include <stdbool.h>
#include <stdint.h>

#include "ai/pathwalk.h"

typedef enum GreetingState {
    GREETING_NONE,
    GREETING_NOW,
    GREETING_DONE, /* till the player has been far enough off */
} GreetingState;

/* All 0 to begin with. */
typedef struct Greeting {
    uint8_t state; /* a GreetingState */
    uint8_t looks; /* it has seen them, or greeted them, for so many */
    bool turning;  /* to where they were: yaw */
    float yaw;
    float clock; /* seconds since it last looked */
} Greeting;

/* One step, after its package's: orders are what that asked for. may: its
 * package is one that greets. */
void greeting_step(Greeting *greeting, const AiStep *step, bool may);

#endif

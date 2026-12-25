/*
 * sequence.h - what an actor has to do, one package after another: OpenMW's
 * AiSequence (apps/openmw/mwmechanics/aisequence.cpp). The first is done
 * until it's over; then it goes to the back if it repeats, else it's gone. A
 * package a script gives takes the place of them all. Before any of them it
 * makes way for a door that swings into it (AiAvoidDoor); and it greets the
 * player (ai/greeting.h).
 *
 * Plain C, tested on a PC (tests/host/test_sequence.c, and beside OpenMW's
 * own code in tools/airef). Memory: the tasks are the caller's, room for at
 * least one.
 */
#ifndef GUAR_AI_SEQUENCE_H
#define GUAR_AI_SEQUENCE_H

#include <stdbool.h>
#include <stdint.h>

#include "ai/follow.h"
#include "ai/greeting.h"
#include "ai/package.h"
#include "ai/pathwalk.h"
#include "ai/wander.h"

/* AiAvoidDoor: running from a door for a second, while it turns; some other
 * way if that got it nowhere. */
typedef struct AiAvoid {
    bool on;
    uint8_t way;      /* 0 to 3: straight from the door, or quarter turns off that */
    float left;       /* seconds */
    V3 door, last;    /* where the door is, and where it stood when it began */
    const void *cell; /* which door that is, for AiWorld.turns */
    uint32_t index;
} AiAvoid;

typedef struct AiSequence {
    AiTask *tasks; /* the first is what it does now */
    uint8_t count;
    int8_t last;  /* the kind it did last (getLastRunTypeId), or AI_NONE */
    bool done;    /* its last step ended a package (isPackageDone) */
    int8_t keeps; /* which of wander and follow is in use: an AiKind */
    AiAvoid avoid;
    Greeting greeting;
    PathWalk walk; /* the first one's way */
    Follow follow;
    Wander wander;
} AiSequence;

/* AiSequence::fill: the packages in order, each task's what set by the
 * caller; the rest is set here. seq keeps the room for its places (all 0 the
 * first time). */
void ai_sequence_init(AiSequence *seq, AiTask *tasks, int count, Dice *dice);

/* AiSequence::stack, for a script's package: it's all the actor has to do
 * from now on. */
void ai_sequence_give(AiSequence *seq, const AiPackage *package, Dice *dice);

/* A door (at that place) has hit it: it makes way. Nothing if it does so
 * already. */
void ai_sequence_avoid(AiSequence *seq, V3 door, const void *cell, uint32_t index);

/* AiSequence::execute, Actors::updateGreetingState and updateMovementSpeed.
 * far: outside the AI's range of the player, where only who travels goes on. */
void ai_sequence_step(AiSequence *seq, const AiWorld *world, const AiBody *body, bool far, float dt,
                      AiOrders *orders);

/* What it does now, or NULL. */
const AiTask *ai_sequence_now(const AiSequence *seq);

/* The package it counts as following by (getActorsFollowing): what it does
 * now, or what comes after it has wandered. NULL: it follows no one. */
AiTask *ai_sequence_follows(const AiSequence *seq);

/* A path grid is going (its cell unloads): nothing points into it any more. */
void ai_sequence_forget(AiSequence *seq, const PathGrid *grid);

#endif

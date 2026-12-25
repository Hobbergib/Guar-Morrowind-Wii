/*
 * follow.h - an actor following someone: OpenMW's AiFollow (apps/openmw/
 * mwmechanics/aifollow.cpp). It begins once it's near them and sees them,
 * keeps its distance (those who began later keep more), turns to them when
 * they've stopped, runs when it falls behind, and ends when its hours are
 * over or it's at the package's place.
 *
 * Plain C, tested on a PC (tests/host/test_sequence.c, and beside OpenMW's
 * own code in tools/airef). Memory: none of its own.
 */
#ifndef GUAR_AI_FOLLOW_H
#define GUAR_AI_FOLLOW_H

#include <stdbool.h>

#include "ai/pathwalk.h"

/* AiFollowStorage: what it keeps while it follows. */
typedef struct Follow {
    float look;   /* seconds until it looks for them again */
    float yaw;    /* it turns to this */
    bool moving;
    bool turning;
} Follow;

/* One step. True once it's over. */
bool follow_step(Follow *follow, const AiStep *step);

#endif

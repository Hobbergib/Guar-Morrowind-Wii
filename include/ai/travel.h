/*
 * travel.h - an actor on its way to a place: by itself (OpenMW's AiTravel,
 * apps/openmw/mwmechanics/aitravel.cpp), or leading someone there, waiting
 * for them when they fall behind (AiEscort, aiescort.cpp).
 *
 * Plain C, tested on a PC (tests/host/test_sequence.c, and beside OpenMW's
 * own code in tools/airef). Memory: none; what they keep is in the AiTask.
 */
#ifndef GUAR_AI_TRAVEL_H
#define GUAR_AI_TRAVEL_H

#include <stdbool.h>

#include "ai/pathwalk.h"

/* AiTask.left and AiTask.behind as those begin. */
#define TRAVEL_LEFT   2.0f   /* TRAVEL_FINISH_TIME, seconds */
#define ESCORT_BEHIND 450.0f /* mMaxDist */

/* One step. True once it's there, near enough for a while, or its hours are
 * over. */
bool travel_step(const AiStep *step);
bool escort_step(const AiStep *step);

#endif

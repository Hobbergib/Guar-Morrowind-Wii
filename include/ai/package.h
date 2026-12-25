/*
 * package.h - what an actor is told to do: wander, travel somewhere, follow
 * someone or lead them there (the AI_W, AI_T, AI_F and AI_E of its record,
 * or a script's AIWander, AITravel, AIFollow and AIEscort), and how far it
 * has got with it. OpenMW's AiPackage and what its kinds keep in themselves
 * (apps/openmw/mwmechanics/aiwander.hpp, aitravel.hpp, ...).
 *
 * Plain C. ai/sequence.h goes through them in order.
 */
#ifndef GUAR_AI_PACKAGE_H
#define GUAR_AI_PACKAGE_H

#include <float.h>
#include <stdbool.h>
#include <stdint.h>

#include "physics/sweep.h"
#include "world/worldstate.h"

/* Numbered as GetCurrentAIPackage answers. */
typedef enum AiKind {
    AI_NONE = -1,
    AI_WANDER,
    AI_TRAVEL,
    AI_ESCORT,
    AI_FOLLOW,
    AI_ACTIVATE, /* nobody in the game has it: ended at once, as with nothing to activate */
} AiKind;

#define AI_NOWHERE FLT_MAX /* a coordinate the package leaves out */

typedef struct AiPackage {
    int8_t kind; /* an AiKind */
    bool repeats;
    uint8_t idles[8];   /* wander: the chances of idle2 to idle9, in 100 */
    int distance;       /* wander: how far from where it began; 0: it stays */
    float hours;        /* wander, follow, escort: of game time it goes on for; 0: for ever */
    V3 to;              /* travel, follow, escort: the place it ends at, or AI_NOWHERE */
    const char *target; /* follow, escort: whom (an object's ID) */
    const char *cell;   /* follow, escort: the interior the place is in; "": outside */
} AiPackage;

/* A package among those an actor has to do, and what it has done of it. */
typedef struct AiTask {
    AiPackage what;
    uint8_t index; /* which of its record's it is (the caller's) */
    float hours_left;
    float reaction;      /* seconds until it first looks round, once it's this one's turn */
    uint8_t turn_checks; /* PathWalk's, kept while others have their turn */
    bool has_home;
    bool spotted; /* follow: it has seen whom it follows */
    bool found;   /* the target is who, whatever else has its ID */
    WorldRef who;
    V3 home;         /* wander: where it began, once has_home */
    float left;      /* travel: seconds until near its place is near enough */
    float behind;    /* escort: how far behind the other may be */
    uint32_t number; /* follow: who began first (from 1 on) keeps closest */
} AiTask;

#endif

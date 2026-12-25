/*
 * pathwalk.h - an actor following a path to where it wants to go: what every
 * AI package shares in OpenMW (AiPackage::pathTo, apps/openmw/mwmechanics/
 * aipackage.cpp), with its PathFinder (pathfinding.cpp: the way over the
 * cell's path grid), its ObstacleCheck (obstacle.cpp: noticing it's stuck,
 * and stepping aside) and its steering (steering.cpp: how fast it turns).
 *
 * OpenMW finds ways over a navigation mesh; Guar over the game's path grids,
 * as OpenMW does with its mesh turned off ([Navigator] enable = false),
 * which is what tools/airef compares this with.
 *
 * Plain C, tested on a PC (tests/host/test_wander.c). Memory: none of its own.
 */
#ifndef GUAR_AI_PATHWALK_H
#define GUAR_AI_PATHWALK_H

#include <stdbool.h>
#include <stdint.h>

#include "ai/pathgrid.h"
#include "core/dice.h"
#include "physics/sweep.h"

/* What the AI sees of its actor. */
typedef struct AiBody {
    V3 position;
    float yaw;            /* radians, 0 north, clockwise */
    float pitch;          /* how far down it looks: where it swims or flies */
    float half_x, half_y; /* its box's half sizes */
    float height;         /* half its box's */
    float max_speed;      /* getMaxSpeed: units a second */
    float speed;          /* getCurrentSpeed: what its last step meant to go */
    /* getPathfindingAgentBounds: the box ways are looked for with, half its
     * height and the largest of its half sizes (outside, the settings' for
     * everyone). */
    float agent_height, agent_reach;
    bool opens_doors;            /* on two legs, or with an inventory */
    bool by_z;                   /* flies, or swims where it is */
    bool only_swims, only_flies; /* isPureWaterCreature, isPureFlyingCreature */
    uint16_t idles;              /* which idles its animations have: bit n, idle n */
    uint8_t idle;                /* the random idle it plays: 2 to 9, or 0 */
} AiBody;

/* What it does about it, for one step (OpenMW's Movement, and playGroup). */
typedef struct AiOrders {
    float side, forward; /* -1 to 1 */
    float turn, tilt;    /* radians, clockwise and downwards */
    uint8_t idle;        /* a random idle to start: 2 to 9, or 0 */
} AiOrders;

/* What a ray stops at (castRay's masks). */
typedef enum AiRay {
    AI_RAY_THINGS, /* placed objects */
    AI_RAY_DOORS,  /* and doors */
    AI_RAY_ALL,    /* and the land, and other actors */
} AiRay;

/* The world as the AI asks about it. ctx is passed back to each. */
typedef struct AiWorld {
    void *ctx;
    const PathGrid *grid; /* the cell's; NULL: none */
    Dice *dice;
    float idle_chance;       /* fIdleChanceMultiplier */
    float activate_distance; /* iMaxActivateDist */
    float hours_a_second;    /* of game time */
    /* castRay: something is between two places. */
    bool (*blocked)(void *ctx, V3 from, V3 to, AiRay ray);
    /* A closed door of the cell's this near, in front of it (getNearbyDoor). */
    bool (*door)(void *ctx, V3 at, float yaw, float distance);
    /* So near the edge of what's loaded that AI stops (isNearInactiveCell). */
    bool (*edge)(void *ctx, V3 at);
    /* Another actor is this near a place (isAreaOccupiedByOtherActor). */
    bool (*occupied)(void *ctx, V3 place, float radius);
    /* The place is in water, or over it (destinationIsAtWater). */
    bool (*wet)(void *ctx, V3 place);
} AiWorld;

/* ObstacleCheck: whether it gets nearer to where it walks. */
typedef struct ObstacleCheck {
    uint8_t state;
    float seconds; /* in this state */
    float initial_distance;
    V3 previous, destination;
} ObstacleCheck;

#define PATHWALK_MAX  96     /* steps kept; a longer way ends early */
#define PATHWALK_GOAL 0xFFFF /* the step that's the goal itself, not a grid point */

typedef struct PathWalk {
    bool constructed;
    bool planned;  /* it's the grid's way (or there's none), not a straight line tried first */
    bool shortcut; /* it goes straight, in the air or water */
    uint8_t turn_checks; /* steps it still looks whether it can reach its next point turning */
    uint8_t next, count; /* steps[next] is the one it walks to */
    uint16_t steps[PATHWALK_MAX];
    V3 goal;
    float reaction; /* seconds until its next look round (AiReactionTimer) */
    ObstacleCheck obstacle;
} PathWalk;

/* What the world's answers are made of, as OpenMW reckons them: */

/* getNearbyDoor: a door is within distance along the ground, at most 60
 * degrees off the way the actor faces. */
bool ai_faces_door(V3 at, float yaw, V3 door, float distance);
/* isNearInactiveCell: within 200 units of the edge of the 3x3 of exterior
 * cells round the player's, or past it. */
bool ai_near_edge(V3 at, int cell_x, int cell_y);
/* destinationIsAtWater: what's straight under a place is water. ground: the
 * height of what's under it (-FLT_MAX: nothing is); water: the water's. */
bool ai_over_water(float z, float ground, float water);

/* AiReactionTimer: time to look round each 0.25 s, give or take 0.1. OpenMW
 * asks each frame; ai_reactions says how often the answer is yes in the
 * frames of a 60th of a second that dt holds, so that who thinks seldom
 * decides as often. */
void ai_reaction_start(float *left, Dice *dice);
int ai_reactions(float *left, float dt, Dice *dice);

/* No path; also AiPackage::reset, before a package is used again. */
void pathwalk_init(PathWalk *walk, Dice *dice);
void pathwalk_clear(PathWalk *walk);

/* PathFinder::buildPath, by the grid: from the actor to goal. */
void pathwalk_build(PathWalk *walk, const AiWorld *world, V3 from, V3 goal);
/* buildStraightPath. */
void pathwalk_straight(PathWalk *walk, V3 goal);

/* isPathConstructed: it has somewhere to go. */
bool pathwalk_going(const PathWalk *walk);
/* A step's place in the world. */
V3 pathwalk_step(const PathWalk *walk, const PathGrid *grid, int step);

/* AiPackage::pathTo: one step of dt seconds towards the path's end (only
 * while pathwalk_going). True once it's there: within tolerance of it, or
 * past the path's last step. A straight path is planned over the grid at
 * the actor's next look round; in the air or in water it keeps looking for
 * a straight way. */
bool pathwalk_go(PathWalk *walk, const AiWorld *world, const AiBody *body, float tolerance,
                 float dt, AiOrders *orders);

/* isEvading: it's stuck, and steps aside. pathwalk_calm: it isn't any more
 * (ObstacleCheck::clear). */
bool pathwalk_evading(const PathWalk *walk);
void pathwalk_calm(PathWalk *walk);

/* updateMovementSpeed: slower near where it goes. */
void ai_slow_near(const AiBody *body, V3 goal, AiOrders *orders);

#endif

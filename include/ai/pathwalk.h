/*
 * pathwalk.h - an actor following a path to where it wants to go: what every
 * AI package shares in OpenMW (AiPackage::pathTo, apps/openmw/mwmechanics/
 * aipackage.cpp), with its PathFinder (pathfinding.cpp: the way over the
 * cell's path grid), its ObstacleCheck (obstacle.cpp: noticing it's stuck,
 * and stepping aside) and its steering (steering.cpp: how fast it turns);
 * and one step of a package's as each kind gets it (AiStep).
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

#include "ai/package.h"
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
    float girth;          /* AiFollow's half extents: 64 for a person, else half its box's depth */
    /* getMaxSpeed, units a second: told to walk, and told to run (which is
     * faster only once it does). */
    float walk_speed, run_speed;
    float effort; /* how much of that its last step meant to go, 0 to 1 */
    /* getPathfindingAgentBounds: the box ways are looked for with, half its
     * height and the largest of its half sizes (outside, the settings' for
     * everyone). */
    float agent_height, agent_reach;
    bool runs;                   /* as it was last told (AiOrders.run) */
    bool opens_doors;            /* on two legs, or with an inventory */
    bool by_z;                   /* flies, or swims where it is */
    bool swims;                  /* it's in the water (isSwimming) */
    bool only_swims, only_flies; /* isPureWaterCreature, isPureFlyingCreature */
    uint16_t idles;              /* which idles its animations have: bit n, idle n */
    uint8_t idle;                /* the random idle it plays: 2 to 9, or 0 */
} AiBody;

/* What it does about it, for one step (OpenMW's Movement, and playGroup). */
typedef struct AiOrders {
    float side, forward; /* -1 to 1 */
    float turn, tilt;    /* radians, clockwise and downwards */
    uint8_t idle;        /* a random idle to start: 2 to 9, or 0 */
    bool run;            /* at its running speed (Flag_Run) */
} AiOrders;

/* Whom a package is about (follow, escort), as they are now. */
typedef struct AiOther {
    V3 at;
    float girth;
    int followers; /* how many follow them */
    float widest;  /* the most girth of those */
    bool first;    /* it's the actor who began to first */
    void *handle;  /* the world's own */
} AiOther;

/* What a ray stops at (castRay's masks). */
typedef enum AiRay {
    AI_RAY_THINGS, /* placed objects */
    AI_RAY_DOORS,  /* and doors */
    AI_RAY_ALL,    /* and the land, and other actors */
} AiRay;

/* The world as the AI asks about it. ctx is passed back to each. */
typedef struct AiWorld {
    void *ctx;
    const void *cell;     /* the one the actor is in: in another it plans its way again */
    const PathGrid *grid; /* that cell's; NULL: none */
    bool outside;
    Dice *dice;
    float idle_chance;       /* fIdleChanceMultiplier */
    float activate_distance; /* iMaxActivateDist */
    float hours_a_second;    /* of game time */
    /* Greeting (ai/greeting.h): where the player's feet are; how near they
     * have to come (0: this actor doesn't greet), how many seconds it takes
     * (iGreetDuration), and from how far off they can be greeted again
     * (fGreetDistanceReset). */
    V3 player;
    float greets_within, greets_for, greets_again;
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
    /* It opens the door near in front of it that's in its way to next, if it
     * can (openDoors). */
    void (*open)(void *ctx, V3 at, float yaw, V3 next);
    /* A door it makes way for (ai/sequence.h's AiAvoid) still turns. */
    bool (*turns)(void *ctx, const void *door, uint32_t index);
    /* Finds whom a task is about (getTarget): false if they aren't here. */
    bool (*find)(void *ctx, AiTask *task, AiOther *other);
    /* Nothing is between their eyes (getLOS); without a handle, the player's. */
    bool (*sees)(void *ctx, const AiOther *other);
    /* The actor is in the interior of that name, or in the exterior cell a
     * place is in. */
    bool (*in_cell)(void *ctx, const char *interior);
    bool (*in_square)(void *ctx, float x, float y);
    /* Memory for so many places an actor wanders between, its own for as
     * long as it lives. NULL: none left. */
    uint16_t *(*room)(void *ctx, int places);
} AiWorld;

/* ObstacleCheck: whether it gets nearer to where it walks. */
typedef struct ObstacleCheck {
    uint8_t state;
    float seconds; /* in this state */
    float initial_distance;
    V3 previous, destination;
} ObstacleCheck;

#define PATHWALK_MAX    96     /* steps kept; a longer way ends early */
#define PATHWALK_GOAL   0xFFFF /* a step that isn't a grid point: where the way was planned to */
#define PATHWALK_BEYOND 0xFFFE /* and where it wants to go, when the way ends far from that */

typedef struct PathWalk {
    bool constructed;
    bool planned;        /* over the grid of cell, not a straight line to be planned yet */
    bool opens;          /* the doors in its way (every package but AiWander) */
    bool shortcut;       /* it goes straight, in the air or water */
    uint8_t turn_checks; /* steps it still looks whether it can reach its next point turning */
    uint8_t next, count; /* steps[next] is the one it walks to */
    uint16_t steps[PATHWALK_MAX];
    V3 goal, beyond;
    const void *cell;     /* where it was when it planned its way */
    const PathGrid *grid; /* what its steps are points of */
    float reaction;       /* seconds until its next look round (AiReactionTimer) */
    ObstacleCheck obstacle;
} PathWalk;

/* One step of dt seconds of a package's: what it goes by, and what it says. */
typedef struct AiStep {
    const AiWorld *world;
    const AiBody *body;
    AiTask *task;
    PathWalk *walk;
    float dt;
    AiOrders *orders;
    bool greets; /* it's greeting the player: what it's at waits */
} AiStep;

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
 * decides as often. ai_reaction_start: seconds until a new one's first. */
float ai_reaction_start(Dice *dice);
int ai_reactions(float *left, float dt, Dice *dice);

/* No path, stuck nowhere: a package's as it begins. reaction: seconds until
 * its first look round. */
void pathwalk_init(PathWalk *walk, float reaction, bool opens);
void pathwalk_clear(PathWalk *walk);
/* The grid its steps are points of is going. */
void pathwalk_forget(PathWalk *walk, const PathGrid *grid);

/* PathFinder::buildPath, by the grid: from the actor to goal. */
void pathwalk_build(PathWalk *walk, const AiWorld *world, V3 from, V3 goal);
/* buildStraightPath. */
void pathwalk_straight(PathWalk *walk, V3 goal);

/* isPathConstructed: it has somewhere to go. */
bool pathwalk_going(const PathWalk *walk);
/* A step's place in the world, and the last one's (while pathwalk_going). */
V3 pathwalk_step(const PathWalk *walk, int step);
V3 pathwalk_end(const PathWalk *walk);

/* AiPackage::pathTo: one step towards goal. True once it's there: within
 * tolerance of it, or past its way's last step. A way is planned over the
 * grid at the actor's next look round, and again whenever the goal has moved
 * from the end of it; in the air or in water it keeps looking for a straight
 * one. */
bool pathwalk_go(const AiStep *step, V3 goal, float tolerance);

/* isEvading: it's stuck, and steps aside. pathwalk_calm: it isn't any more
 * (ObstacleCheck::clear). */
bool pathwalk_evading(const PathWalk *walk);
void pathwalk_calm(PathWalk *walk);

/* zTurn: turns towards an angle as fast as it turns; true (and it doesn't)
 * if it's within epsilon radians of it already. */
bool ai_turn_to(const AiStep *step, float yaw, float epsilon);

/* getMaxSpeed and getCurrentSpeed, as the step's orders have it running. */
float ai_max_speed(const AiStep *step);
float ai_speed(const AiStep *step);

/* updateMovementSpeed: slower near where it goes. */
void ai_slow_near(const AiBody *body, V3 goal, AiOrders *orders);

#endif

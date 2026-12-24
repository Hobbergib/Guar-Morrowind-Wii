/*
 * wander.h - an actor with nothing to do: standing, playing its idles, and
 * walking to points of the path grid near where it began. OpenMW's AiWander
 * (apps/openmw/mwmechanics/aiwander.cpp), which nearly every actor in the
 * game has.
 *
 * Its states: it chooses (an idle by the chances its record gives, or to
 * go), idles until the idle has played, or walks to a random point of those
 * within its distance that can be reached from where it began. Without a
 * grid it now and then goes straight to somewhere near where it began.
 *
 * OpenMW does this every frame. Guar does it every step, which is longer
 * for actors farther away (scene/actors.h): what it counts in frames is
 * counted in 60ths of a second here.
 *
 * Plain C, tested on a PC (tests/host/test_wander.c, and beside OpenMW's own
 * code in tools/airef). Memory: each actor's allowed points (2 bytes each)
 * are the caller's.
 */
#ifndef GUAR_AI_WANDER_H
#define GUAR_AI_WANDER_H

#include <stdbool.h>
#include <stdint.h>

#include "ai/pathwalk.h"

typedef struct WanderPackage {
    int distance;     /* how far from where it began; 0: it stays */
    int hours;        /* of game time it goes on for; 0: for ever */
    uint8_t idles[8]; /* the chances of idle2 to idle9, in 100 */
} WanderPackage;

typedef enum WanderState {
    WANDER_CHOOSE,
    WANDER_IDLE,
    WANDER_MOVE, /* about to: it has yet to choose where */
    WANDER_WALK,
} WanderState;

/* An allowed place: a grid point, or one of these. */
#define WANDER_START   0xFFFF /* where it began */
#define WANDER_PARTWAY 0x8000 /* part of the way along the only point's link: its number below */

typedef struct Wander {
    PathWalk walk;
    V3 start;       /* where it began */
    V3 destination; /* when it has one */
    bool has_destination;
    uint8_t state;
    bool manual;        /* it walks straight, without the grid */
    bool by_grid;       /* its path is the grid's */
    bool along_grid;    /* it may use the grid */
    bool populate;      /* its allowed places aren't worked out yet */
    bool trim_current;  /* its last place was taken out of the allowed */
    uint8_t idle;       /* the idle it chose: 2 to 9, or 0 */
    uint16_t bad_idles; /* chosen, and its animations haven't got them: bit n, idle n */
    uint16_t current;   /* the allowed place it's at, or goes to */
    uint16_t only;      /* the only grid point in reach (WANDER_PARTWAY's) */
    uint16_t *allowed;
    uint16_t allowed_count, allowed_max;
    float hours_left;
    float reaction;   /* seconds until its next decision */
    float idle_place; /* seconds since an idle actor's place was looked at */
    float stuck;      /* 60ths of a second it has been evading */
} Wander;

/* How many allowed places an actor that begins at start may have: what
 * wander_init wants room for. */
int wander_places(const PathGrid *grid, const WanderPackage *package, V3 start);

/* Begins at start, choosing. room: allowed_max places. */
void wander_init(Wander *wander, const WanderPackage *package, V3 start, uint16_t *room,
                 int allowed_max, Dice *dice);

/* One step of dt seconds. True when the package's hours are over: the
 * actor goes on to its next package, or has none (wander_again: this one
 * repeats). */
bool wander_step(Wander *wander, const WanderPackage *package, const AiWorld *world,
                 const AiBody *body, float dt, AiOrders *orders);

void wander_again(Wander *wander, Dice *dice);

/* An allowed place in the world. */
V3 wander_place(const Wander *wander, const WanderPackage *package, const PathGrid *grid,
                uint16_t place);

#endif

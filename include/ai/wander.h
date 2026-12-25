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
 * code in tools/airef). Memory: each actor's allowed places (2 bytes each)
 * are the world's (AiWorld.room).
 */
#ifndef GUAR_AI_WANDER_H
#define GUAR_AI_WANDER_H

#include <stdbool.h>
#include <stdint.h>

#include "ai/package.h"
#include "ai/pathwalk.h"

typedef enum WanderState {
    WANDER_CHOOSE,
    WANDER_IDLE,
    WANDER_MOVE, /* about to: it has yet to choose where */
    WANDER_WALK,
} WanderState;

/* An allowed place: a grid point, or one of these. */
#define WANDER_START   0xFFFF /* where it began */
#define WANDER_PARTWAY 0x8000 /* part of the way along the only point's link: its number below */

/* AiWanderStorage: what one wandering package leaves to the next, if no
 * other kind that keeps something comes between them; and where the package
 * whose turn it is goes. */
typedef struct Wander {
    V3 destination; /* when it has one */
    bool has_destination;
    bool by_grid; /* its path there is the grid's */
    uint8_t state;
    bool manual;        /* it walks straight, without the grid */
    bool along_grid;    /* it may use the grid */
    bool populate;      /* its allowed places aren't worked out yet */
    bool trim_current;  /* its last place was taken out of the allowed */
    bool greeting;      /* it stands till it has greeted the player, and its idle2 is over */
    uint8_t idle;       /* the idle it chose: 2 to 9, or 0 */
    uint16_t bad_idles; /* chosen, and its animations haven't got them: bit n, idle n */
    uint16_t current;   /* the allowed place it's at, or goes to */
    uint16_t only;      /* the only grid point in reach (WANDER_PARTWAY's) */
    /* Its allowed places: points of a grid, within a distance of where it began. */
    const PathGrid *grid;
    V3 start;
    int distance;
    uint16_t *allowed;
    uint16_t allowed_count, allowed_max;
    float reaction;   /* seconds until its next decision */
    float idle_place; /* seconds since an idle actor's place was looked at */
    float stuck;      /* 60ths of a second it has been evading */
} Wander;

/* Choosing, nowhere worked out; it keeps its room and where it goes (all 0
 * the first time). */
void wander_init(Wander *wander, Dice *dice);

/* The grid its places are points of is going: it finds others when it can. */
void wander_forget(Wander *wander, const PathGrid *grid);

/* One step. True when the package's hours are over. */
bool wander_step(Wander *wander, const AiStep *step);

/* An allowed place in the world. */
V3 wander_place(const Wander *wander, uint16_t place);

#endif

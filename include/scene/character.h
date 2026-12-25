/*
 * character.h - what an actor plays for what it's doing, and how fast that
 * takes it: the part of OpenMW's CharacterController (apps/openmw/
 * mwmechanics/character.cpp) that standing, walking, running, swimming and
 * turning need.
 *
 * As there, all movement comes from the animations: a walk cycle is played
 * as fast as the actor's speed asks, and where it takes the movement root,
 * turned to the way the actor means to go, is how the actor moves. Standing
 * idles sway it about too. One group plays at a time (OpenMW's defaults: no
 * smooth transitions, no turning to the movement's direction), so what
 * OpenMW plays hidden underneath isn't kept.
 *
 * Plain C, tested on a PC (tests/host/test_character.c). Memory: none of its
 * own.
 */
#ifndef GUAR_SCENE_CHARACTER_H
#define GUAR_SCENE_CHARACTER_H

#include <stdbool.h>
#include <stdint.h>

#include "scene/animplay.h"
#include "scene/animset.h"

/* What about an actor doesn't change. */
typedef struct CharacterKind {
    bool biped;    /* turns on the spot with the turning groups */
    bool creature; /* not an NPC: its cycle's speed is its walk's (a game's habit) */
    bool flies;
    float walk, run, swim, fly; /* units a second; it swims run / walk as fast when it runs */
    float stride;               /* what the animations' movement is multiplied by */
    float fall;                 /* what its speed is multiplied by in the air */
} CharacterKind;

/* What an actor is asked to do for a step (OpenMW's Movement): to go
 * sideways (right) and forward, each -1 to 1, and how far it turns. */
typedef struct CharacterAsk {
    float side, forward;
    float turn; /* radians, clockwise from above */
    bool run;   /* Stance_Run */
} CharacterAsk;

typedef enum CharacterMove {
    CHARACTER_STILL,
    CHARACTER_FORWARD,
    CHARACTER_BACK,
    CHARACTER_LEFT,
    CHARACTER_RIGHT,
    CHARACTER_TURN_LEFT,
    CHARACTER_TURN_RIGHT,
} CharacterMove;

typedef struct Character {
    AnimPlay play;
    uint8_t move;      /* a CharacterMove */
    uint8_t idle;      /* the random idle playing (ANIM_IDLE2 to ANIM_IDLE9), or ANIM_IDLE */
    uint8_t idle_next; /* the one asked for since, which waits for its end, or ANIM_IDLE */
    bool swims;        /* the state is a swimming one */
    bool runs;         /* the state is a running one */
    bool run;          /* it was last asked to run */
    bool adjusts;      /* the cycle is played as fast as the actor goes */
    bool cycle_moves;  /* the cycle's movement root moves it (else its speed does) */
    bool strafes;
    float idle_left;    /* seconds until the random idle ends */
    float turn_hold;    /* seconds a turn on the spot goes on after the last */
    float cycle_speed;  /* how fast the cycle goes by itself */
    float speed_factor; /* how much of its speed the last step asked for */
} Character;

/* Standing in its idle, from the start. */
void character_init(Character *c, const AnimSet *set);

/* getMaxSpeed: how fast it goes where it is, told to walk or to run. As
 * there, running is only faster once it does (or in the air). */
float character_max_speed(const Character *c, const CharacterKind *kind, bool run, bool in_water,
                          bool on_ground);

/* How much of that the last step meant to go (getCurrentSpeed's share). */
float character_effort(const Character *c);

/* CharacterController::playGroup for the AI's idles (idle2 to idle9), once
 * from start to stop. While one plays, another waits for its end, and the
 * same one goes on. False if the set hasn't got it. */
bool character_play_idle(Character *c, const AnimSet *set, AnimGroupId idle);

/* Whether that idle still plays. */
bool character_idles(const Character *c, AnimGroupId idle);

/* CharacterController::update: dt seconds of what's asked. velocity: how
 * fast that takes the actor (right and forward, units a second), in the
 * way it faces once it has turned. */
void character_step(Character *c, const AnimSet *set, const CharacterKind *kind,
                    const CharacterAsk *ask, bool in_water, bool on_ground, float dt,
                    float velocity[2]);

#endif

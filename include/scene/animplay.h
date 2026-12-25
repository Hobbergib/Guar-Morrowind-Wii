/*
 * animplay.h - one actor's place in its animations (scene/animset.h): the
 * group it plays, how far into it, how fast and how many more times round,
 * as an AnimState of OpenMW's Animation (apps/openmw/mwrender/animation.cpp:
 * play, reset, runAnimation). One group plays at a time: OpenMW's lower
 * priority groups are hidden by it, and start again when it ends.
 *
 * Plain C, tested on a PC (tests/host/test_character.c). Memory: none of its
 * own.
 */
#ifndef GUAR_SCENE_ANIMPLAY_H
#define GUAR_SCENE_ANIMPLAY_H

#include <stdbool.h>
#include <stdint.h>

#include "scene/animset.h"

#define ANIMPLAY_FOREVER 0xFFFFFFFFu /* OpenMW's loop count for what goes on until stopped */

typedef struct AnimPlay {
    uint8_t group; /* an AnimGroupId; ANIM_GROUPS: none */
    bool playing;  /* not at its stop yet */
    float time;    /* seconds from the group's start */
    float speed;
    uint32_t loops; /* more times round */
} AnimPlay;

/* Plays a group from completion (0 its start, 1 its stop), at normal speed.
 * False, and nothing plays, if the set hasn't got it. */
bool animplay_start(AnimPlay *play, const AnimSet *set, AnimGroupId group, float completion,
                    uint32_t loops);

/* How far through the group it is: 0 at its start, 1 at its stop. */
float animplay_completion(const AnimPlay *play, const AnimSet *set);

/* Animation::runAnimation: dt seconds on, at its speed. Adds to moved how
 * far that took the movement root along the ground (the model's space). */
void animplay_run(AnimPlay *play, const AnimSet *set, float dt, float moved[2]);

#endif

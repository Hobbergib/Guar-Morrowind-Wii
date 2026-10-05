/*
 * headbob.h - the first-person camera's head bobbing, as OpenMW's (its
 * camera scripts, files/data/scripts/omw/camera/head_bobbing.lua and
 * camera.lua): the eye dips at every step and rolls a little to each side,
 * by how far the player has moved, fading in on the ground and out in the
 * air. OpenMW's settings: a step is 90 units, the eye moves 3 units up and
 * down, and rolls 0.2 degrees.
 *
 * Plain C with no libogc dependency, so it's tested on a PC.
 */
#ifndef GUAR_SCENE_HEADBOB_H
#define GUAR_SCENE_HEADBOB_H

#include <stdbool.h>

typedef struct HeadBob {
    float total_movement; /* units walked, slowed at high speed */
    float smoothed_speed;
    float weight; /* 0 to 1: fades the effect in and out */
    float offset; /* out: the eye's height change */
    float roll;   /* out: the view's roll, in radians */
} HeadBob;

/* One frame of dt seconds, at speed units a second (the player's, as
 * OpenMW's Actor.getCurrentSpeed); enabled off fades nothing in. step,
 * height, and roll_degrees are the settings. */
void headbob_update(HeadBob *bob, float speed, bool on_ground, bool enabled, float dt, float step,
                    float height, float roll_degrees);

#endif

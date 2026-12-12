/*
 * eyepoint.h - where the first-person eye is, from the feet, as OpenMW's
 * first-person camera has it: on the first-person skeleton's head
 * (MWRender::Camera follows its "Camera" or "Head" node), with "Bip01
 * Neck" turned by three quarters of the view's pitch about the body's
 * sideways axis (NpcAnimation's RotateController; the other quarter is for
 * aiming, which there isn't yet), so looking down carries the eye forward.
 * The converter poses the skeleton at the start of its idle animation and
 * gives the neck joint and the eye (tools/converter/firstperson.py), scaled
 * by the race's height.
 *
 * Plain C with no libogc dependency, so it's tested on a PC.
 */
#ifndef GUAR_SCENE_EYEPOINT_H
#define GUAR_SCENE_EYEPOINT_H

/* OpenMW's share of the pitch the neck turns by (0.75 + 0.25 x aiming). */
#define EYEPOINT_NECK_TURN 0.75f

/* In the player's own frame, from the feet: x right, y forward, z up. */
typedef struct EyePoint {
    float neck[3]; /* the joint the head turns about */
    float head[3]; /* the eye, looking straight ahead */
} EyePoint;

/* From the feet to the eye, in the world's frame: facing yaw (radians, 0
 * north, clockwise) and looking pitch (radians, up positive). */
void eyepoint_offset(const EyePoint *e, float yaw, float pitch, float out[3]);

#endif

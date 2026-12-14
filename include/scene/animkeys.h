/*
 * animkeys.h - keyframe animations a model plays by itself (the .gmd's
 * animation section, tools/converter/anim.py; docs/formats.md), posed as
 * OpenMW poses them.
 *
 * Each track moves one bone of the model's skeleton (scene/skinpose.h): its
 * time is OpenMW's ControllerFunction (frequency x clock + phase, cycled,
 * reversed or held within its range), and its keys are interpolated as
 * OpenMW's ValueInterpolator does: rotations by spherical interpolation or
 * a step; translations and scales straight, by a cubic Hermite curve (the
 * converter worked out TCB keys' tangents), or a step. A channel without
 * keys keeps the bone's own value. The clock is OpenMW's rendering
 * simulation time: seconds of play, stopped while the game is paused.
 *
 * An actor's animation (a creature's idle, from its .kf) also has a group:
 * its tracks' clock is the group's time, which runs from the group's start
 * to its loop stop and then round from its loop start, as OpenMW's
 * Animation::runAnimation plays a looping group, and its movement root's
 * sideways translation is reset each pose (ResetAccumRootCallback).
 *
 * Plain C, tested on a PC (tests/host/test_animkeys.c). Memory: none of its
 * own; the section stays in the model's file.
 */
#ifndef GUAR_SCENE_ANIMKEYS_H
#define GUAR_SCENE_ANIMKEYS_H

#include <stdbool.h>
#include <stdint.h>

#include "scene/skinpose.h"

#define ANIMKEYS_MAX_TRACKS SKINPOSE_MAX_BONES /* a bone each at most */

/* A track's mode: what its time does outside [start, stop]. */
#define ANIMKEYS_CYCLE    0
#define ANIMKEYS_REVERSE  2
#define ANIMKEYS_CONSTANT 4

/* A channel's keys: (time, value) each; Hermite: (time, value, in, out). */
#define ANIMKEYS_LINEAR  1
#define ANIMKEYS_HERMITE 2 /* translations and scales only */
#define ANIMKEYS_STEP    5 /* the NIF's constant keys */

enum { ANIMKEYS_ROTATION, ANIMKEYS_TRANSLATION, ANIMKEYS_SCALE, ANIMKEYS_CHANNELS };

#define ANIMKEYS_HAS_GROUP   0x0001 /* AnimHeader.flags: an AnimGroup follows the header */
#define ANIMKEYS_GROUP_TIMED 0x01   /* AnimTrack.flags: its clock is the group's time */
#define ANIMKEYS_NO_BONE     0xFFFF

/* The section's layout, in the file's byte order (big-endian on the Wii). */
typedef struct AnimHeader {
    uint16_t track_count;
    uint16_t flags;
    uint32_t tracks_offset, keys_offset; /* from the section's start */
    uint32_t float_count;                /* the keys: one pool of floats */
} AnimHeader;

/* The group an actor plays, looping for ever (seconds of the .kf). */
typedef struct AnimGroup {
    float start, stop, loop_start, loop_stop;
    uint16_t accum; /* the movement root's bone, or ANIMKEYS_NO_BONE */
    uint16_t reserved;
} AnimGroup;

typedef struct AnimChannel {
    uint16_t count; /* keys; 0: none (the bone's own value) */
    uint8_t kind;   /* ANIMKEYS_LINEAR, _HERMITE or _STEP */
    uint8_t reserved;
    uint32_t first; /* its first key's float in the pool */
} AnimChannel;

typedef struct AnimTrack {
    uint16_t bone;
    uint8_t mode;
    uint8_t flags; /* ANIMKEYS_GROUP_TIMED */
    float frequency, phase, start, stop;
    float rest_rotation[9]; /* row-major: the bone's own, for channels without keys */
    float rest_translation[3];
    float rest_scale;
    AnimChannel channels[ANIMKEYS_CHANNELS];
} AnimTrack;

typedef struct AnimView {
    const AnimHeader *header;
    const AnimTrack *tracks;
    const float *keys;
    const AnimGroup *group; /* NULL: none */
} AnimView;

/* Points view at an animation section of size bytes, for a skeleton of
 * bone_count bones, checking every track's bone, mode and channels, and
 * that every key is inside the pool. False if not. The section must be
 * 4-byte aligned. */
bool animkeys_view(const uint8_t *section, uint32_t size, uint16_t bone_count, AnimView *view);

/* Points view at a section animkeys_view has already accepted. */
void animkeys_point(const uint8_t *section, AnimView *view);

/* OpenMW's ControllerFunction::calculate: the track's time at this clock. */
float animkeys_time(const AnimTrack *track, double clock);

/* The group's time this many seconds after it started: on to its loop stop,
 * then round from its loop start (held there if the loop has no length). */
double animkeys_group_time(const AnimGroup *group, double clock);

/* One channel's value at time: width floats (4: a quaternion w, x, y, z;
 * 3: a translation; 1: a scale). The channel must have keys. */
void animkeys_value(const AnimView *view, const AnimChannel *channel, int width, float time,
                    float *out);

/* The track's bone's local transform at this clock: its animated (or own)
 * rotation, translation and scale, as a 3x4 matrix. */
void animkeys_local(const AnimView *view, const AnimTrack *track, double clock, SkinMtx out);

/* Overwrites the animated bones' locals[] (filled by skinpose_locals) with
 * their pose at this clock, and resets the group's movement root. */
void animkeys_pose(const AnimView *view, double clock, SkinMtx *locals);

#endif

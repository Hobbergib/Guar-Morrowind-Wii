/*
 * animset.h - the animations actors share (.gan, tools/converter/animset.py;
 * docs/formats.md): every group a skeleton's actors play (idles, walking,
 * turning), kept in memory once, each actor playing its own part of it
 * (scene/animplay.h), as OpenMW's Animation plays the .kf files it loads
 * once.
 *
 * A model names its set and says which of the set's bones each of its own
 * is (scene/animkeys.h); animset_pose then gives those bones their places at
 * a time of a group. The movement root ("Bip01") keeps only its height:
 * where the animation takes it along the ground moves the actor instead
 * (animset_root).
 *
 * Plain C, tested on a PC (tests/host/test_animset.c). Memory: none of its
 * own; the file stays in the asset cache (scene/assets.h).
 */
#ifndef GUAR_SCENE_ANIMSET_H
#define GUAR_SCENE_ANIMSET_H

#include <stdbool.h>
#include <stdint.h>

#include "scene/skinpose.h"

#define ANIMSET_MAX_BONES SKINPOSE_MAX_BONES
#define ANIMSET_TICKS     120.0f /* key times are in 120ths of a second */
#define ANIMSET_NO_BONE   0xFFFF

/* The groups, in the converter's order (animset.py's GROUPS, then HELD). */
typedef enum AnimGroupId {
    ANIM_IDLE,
    ANIM_IDLE2,
    ANIM_IDLE3,
    ANIM_IDLE4,
    ANIM_IDLE5,
    ANIM_IDLE6,
    ANIM_IDLE7,
    ANIM_IDLE8,
    ANIM_IDLE9,
    ANIM_WALK_FORWARD,
    ANIM_WALK_BACK,
    ANIM_WALK_LEFT,
    ANIM_WALK_RIGHT,
    ANIM_TURN_LEFT,
    ANIM_TURN_RIGHT,
    ANIM_RUN_FORWARD,
    ANIM_IDLE_SWIM,
    ANIM_SWIM_FORWARD,
    ANIM_SWIM_BACK,
    ANIM_SWIM_LEFT,
    ANIM_SWIM_RIGHT,
    ANIM_SWIM_RUN_FORWARD,
    ANIM_SWIM_TURN_LEFT,
    ANIM_SWIM_TURN_RIGHT,
    ANIM_DEATH1, /* the dead's: only their last pose */
    ANIM_SWIM_DEATH,
    ANIM_GROUPS, /* also: none */
} AnimGroupId;

/* The file's layout (big-endian on the Wii, like it). */
typedef struct GanHeader {
    char magic[4]; /* "GANS" */
    uint16_t version;
    uint16_t bone_count, group_count;
    uint16_t root; /* the movement root's bone, or ANIMSET_NO_BONE */
    uint32_t bones_offset, groups_offset, tracks_offset, vectors_offset, turns_offset, names_offset;
    uint32_t vector_count, turn_count, names_size;
} GanHeader;

typedef struct GanBone {
    uint32_t name;                            /* offset into the names */
    float rotation[9], translation[3], scale; /* its own, for channels without keys */
} GanBone;

typedef struct GanGroup {
    uint32_t name;
    float length; /* seconds; the times below count from the group's start */
    float loop_start, loop_stop;
    float velocity;       /* of the movement root along the ground, units a second */
    float start;          /* the .kf's time */
    uint32_t first_track; /* one track a bone */
    uint32_t reserved;
} GanGroup;

typedef struct GanTrack {
    uint32_t turns, vectors; /* its first rotation key; its first translation key, then scales */
    uint16_t turn_count, move_count, scale_count, reserved;
} GanTrack;

typedef struct GanTurn { /* a rotation key: a quaternion in 32767ths, interpolated straight */
    uint16_t tick;
    int16_t w, x, y, z;
} GanTurn;

typedef struct GanVector { /* a translation key, or a scale (in v[0]) */
    float v[3];
    uint16_t tick, reserved;
} GanVector;

typedef struct AnimSet {
    const GanHeader *header; /* NULL: none */
    const GanBone *bones;
    const GanGroup *groups;
    const GanTrack *tracks;
    const GanVector *vectors;
    const GanTurn *turns;
    int8_t group[ANIM_GROUPS]; /* each group's place in the file, or -1 */
} AnimSet;

/* Points set at a file of size bytes, checking that everything it names is
 * inside it and in order. False if not. The file must be 4-byte aligned. */
bool animset_parse(AnimSet *set, const uint8_t *file, uint32_t size);

/* The file moved (the asset cache slides files together). */
void animset_rebase(AnimSet *set, const uint8_t *file);

/* A group's name, as the .kf files have it ("walkforward"); "" for none. */
const char *animset_name(AnimGroupId id);

/* A group's times and speed, or NULL if the set hasn't got it, or there's no
 * set (NULL: an actor whose model couldn't be loaded). */
const GanGroup *animset_group(const AnimSet *set, AnimGroupId id);

/* Gives each of a model's bones that the set moves (map[i]: its bone in the
 * set, or ANIMSET_NO_BONE) its transform relative to its parent, this many
 * seconds into the group. Bones with none keep what locals has. */
void animset_pose(const AnimSet *set, AnimGroupId id, float time, const uint16_t *map,
                  int bone_count, SkinMtx *locals);

/* Where the movement root is along the ground at a time of the group, in
 * the model's space. */
void animset_root(const AnimSet *set, AnimGroupId id, float time, float out[2]);

#endif

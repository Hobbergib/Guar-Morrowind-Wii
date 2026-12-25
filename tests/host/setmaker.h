/*
 * setmaker.h - animation sets (scene/animset.h) made by hand for the tests,
 * in this machine's byte order: two bones, the movement root ("Bip01") and
 * a hand, and whatever groups a test adds.
 */
#ifndef GUAR_TESTS_SETMAKER_H
#define GUAR_TESTS_SETMAKER_H

#include <math.h>
#include <stddef.h>
#include <string.h>

#include "scene/animset.h"

#define MAKER_GROUPS 12

typedef struct SetFile {
    GanHeader header;
    GanBone bones[2];
    GanGroup groups[MAKER_GROUPS];
    GanTrack tracks[2 * MAKER_GROUPS];
    GanVector vectors[128];
    GanTurn turns[64];
    char names[256];
} SetFile;

static inline void maker_begin(SetFile *f)
{
    memset(f, 0, sizeof *f);
    memcpy(f->header.magic, "GANS", 4);
    f->header.version = 1;
    f->header.bone_count = 2;
    f->header.root = 0;
    f->header.bones_offset = (uint32_t)offsetof(SetFile, bones);
    f->header.groups_offset = (uint32_t)offsetof(SetFile, groups);
    f->header.tracks_offset = (uint32_t)offsetof(SetFile, tracks);
    f->header.vectors_offset = (uint32_t)offsetof(SetFile, vectors);
    f->header.turns_offset = (uint32_t)offsetof(SetFile, turns);
    f->header.names_offset = (uint32_t)offsetof(SetFile, names);
    strcpy(f->names, "bip01");
    f->header.names_size = 6;
    for (int b = 0; b < 2; b++) {
        f->bones[b].rotation[0] = f->bones[b].rotation[4] = f->bones[b].rotation[8] = 1.0f;
        f->bones[b].scale = 1.0f;
    }
    f->bones[1].translation[0] = 10.0f; /* the hand's own place */
}

/* A group of so many seconds whose movement root goes from the ground's
 * origin to (x, y), at height 60, at an even speed. */
static inline int maker_group(SetFile *f, const char *name, float length, float loop_start,
                              float loop_stop, float x, float y)
{
    int i = f->header.group_count++;
    GanGroup *g = &f->groups[i];
    g->name = f->header.names_size;
    strcpy(f->names + f->header.names_size, name);
    f->header.names_size += (uint32_t)strlen(name) + 1;
    g->length = length;
    g->loop_start = loop_start;
    g->loop_stop = loop_stop;
    g->velocity = length > 0.0f ? sqrtf(x * x + y * y) / length : 0.0f;
    g->first_track = 2 * (uint32_t)i;
    GanTrack *root = &f->tracks[g->first_track];
    root->vectors = f->header.vector_count;
    root->move_count = 2;
    GanVector *v = &f->vectors[f->header.vector_count];
    v[0] = (GanVector){ { 0.0f, 0.0f, 60.0f }, 0, 0 };
    v[1] = (GanVector){ { x, y, 60.0f }, (uint16_t)(length * ANIMSET_TICKS + 0.5f), 0 };
    f->header.vector_count += 2;
    return i;
}

#endif

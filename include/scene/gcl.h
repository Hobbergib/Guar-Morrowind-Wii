/*
 * gcl.h - the cell file's layout (.gcl, docs/formats.md), for the modules
 * that read it (scene/cell.c, scene/cellstate.c). Big-endian like the Wii,
 * so these structs overlay the file.
 */
#ifndef GUAR_SCENE_GCL_H
#define GUAR_SCENE_GCL_H

#include <gctypes.h>

#define GCL_FLAG_INTERIOR     0x0001
#define GCL_FLAG_HAS_ENTRANCE 0x0002
#define GCL_FLAG_HAS_LIGHTING 0x0004
#define GCL_FLAG_SNOWY        0x0008

struct GclHeader {
    char magic[4];
    u16 version;
    u16 flags;
    u32 model_count;
    u32 ref_count;
    u32 models_offset;
    u32 refs_offset;
    u8 ambient[4];
    u8 sunlight[4];
    u8 fog[4];
    f32 fog_density;
    f32 bounds_min[3];
    f32 bounds_max[3];
    f32 start[3];
    f32 start_yaw;
    u32 light_count;
    u32 lights_offset;
    u32 ids_offset;
    u8 reserved[4];
};

struct GclModel {
    u32 name_offset;
    u32 first_ref;
    u32 ref_count;
    u32 reserved;
};

struct GclRef {
    f32 matrix[3][4]; /* rotation x scale, then translation: a GX Mtx */
    f32 center[3];    /* bounding sphere, in world space */
    f32 radius;
    u16 lights[8]; /* the cell light in each GX light slot, or NO_LIGHT */
};

/* A placed object's identity (world/worldstate.h), parallel to the refs. */
struct GclRefId {
    u32 number; /* in the content file that created it */
    u16 file;   /* that file's place in the load order */
    u16 flags;  /* GCL_REF_ACTOR, GCL_REF_NO_COLLISION */
};

#define GCL_REF_ACTOR        0x0001 /* turns about Z only (creatures, NPCs) */
#define GCL_REF_NO_COLLISION 0x0002 /* nothing collides with it: items, as in OpenMW */

struct GclLight {
    f32 position[3];
    f32 reach;
    f32 attenuation[3]; /* constant, linear, quadratic */
    u8 color[4];
    u16 flags;
    u8 slot; /* 0-6: GX_LIGHT0-6 */
    u8 reserved[13];
};

#define NO_LIGHT    0xFFFF
#define POINT_SLOTS 7 /* GX_LIGHT7 is the sun's (scene/model.c) */

_Static_assert(sizeof(struct GclHeader) == 96, "the .gcl header is 96 bytes");
_Static_assert(sizeof(struct GclModel) == 16, "a .gcl model entry is 16 bytes");
_Static_assert(sizeof(struct GclRef) == 80, "a .gcl reference is 80 bytes");
_Static_assert(sizeof(struct GclLight) == 48, "a .gcl light is 48 bytes");
_Static_assert(sizeof(struct GclRefId) == 8, "a .gcl reference id is 8 bytes");

#endif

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
    u32 doors_offset;        /* 0: none */
    u32 scripts_offset;      /* the objects with local scripts; 0: none */
    u32 names_offset;        /* every placed object's ID (GclRefName); 0: none */
    u32 display_name_offset; /* the cell's name for scripts (GetPCCell); 0: none (older packs) */
    u32 actors_offset;       /* the placed creatures' boxes (GclActor); 0: none */
    u32 reserved[4];
};

/* A placed creature or NPC (tools/converter/actors.py): its collision box,
 * for putting it on the ground as OpenMW's World::adjustPosition does
 * (scene/actorsettle.c) and for walking into (scene/cellcollide.c). The table is a u32 count and a
 * reserved u32, then these. */
struct GclActor {
    u32 ref;   /* its index in the placed objects */
    u16 flags; /* GCL_ACTOR_SETTLES, GCL_ACTOR_DEAD */
    u16 reserved;
    f32 half[3];   /* the box's half extents, as placed (scaled; world-aligned) */
    f32 offset[3]; /* the box's center from the creature's origin, as placed */
    /* The reference's own scale (XSCL), what GetScale says. Its matrix is
     * this times what drawing adds (Class::adjustScale): a creature's
     * record's scale; an NPC's race, sideways by its weight and upwards by
     * its height. Moving it keeps those (scene/cellstate.c). */
    f32 scale;
};
#define GCL_ACTOR_SETTLES 0x0001 /* traced down onto the ground (it neither flies nor swims) */
/* It starts dead: OpenMW turns a dead actor's collision off once its death
 * has played (Actors::update), and one that starts dead lies there already. */
#define GCL_ACTOR_DEAD 0x0002

/* A placed object whose record has a script (its local script); the table
 * is a u32 count and a reserved u32, then these, then their strings. In
 * the order OpenMW runs them (by record type, then as the cell lists them),
 * drawn or not (NPCs and creatures aren't drawn yet). */
struct GclScripted {
    u32 number; /* its identity (GclRefId) */
    u16 file;
    u16 flags;  /* GCL_REF_ACTOR */
    u32 ref;    /* its index in the placed objects, or GCL_NO_REF if not drawn */
    f32 pos[3]; /* where it was placed (DATA) */
    f32 rot[3];
    f32 scale;  /* XSCL */
    u32 object; /* offsets in the file of NUL-terminated strings: */
    u32 script; /* the object's ID and its script's */
};
#define GCL_NO_REF 0xFFFFFFFFu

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

/* A placed object's ID, parallel to the refs, for scripts that name it
 * ("chest_01"->Disable); the IDs' strings follow the table. */
struct GclRefName {
    u32 hash; /* of the ID: scriptlocals_hash (FNV-1a, ASCII lowercased) */
    u32 name; /* offset in the file of the NUL-terminated ID */
};

#define GCL_REF_ACTOR 0x0001 /* turns about Z only (creatures, NPCs) */
#define GCL_REF_NO_COLLISION \
    0x0002 /* its triangles don't collide: items, and actors (their box does) */

/* A door that leads somewhere; the doors' table is a u32 count and a
 * reserved u32, then these, then their strings. */
struct GclDoor {
    u32 ref;         /* an index into the placed objects */
    f32 position[3]; /* where it puts the player's feet */
    f32 rotation[3]; /* the player's rotation there (radians; Z is used) */
    u16 flags;       /* GCL_DOOR_ */
    u16 lock;        /* lock level, 0 if not locked */
    u32 interior;    /* offsets in the file of NUL-terminated strings: the */
    u32 name;        /* destination interior's name ("" outside), the door's */
    u32 label;       /* name, and the destination's name to show */
};

#define GCL_DOOR_EXTERIOR 0x0001 /* leads outside, to the cell its position is in */
#define GCL_DOOR_LOCKED   0x0002
#define GCL_DOOR_SWINGS   0x0004 /* leads nowhere: swings open (OpenMW: 90 degrees) */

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

_Static_assert(sizeof(struct GclHeader) == 128, "the .gcl header is 128 bytes");
_Static_assert(sizeof(struct GclScripted) == 48, "a .gcl scripted object is 48 bytes");
_Static_assert(sizeof(struct GclModel) == 16, "a .gcl model entry is 16 bytes");
_Static_assert(sizeof(struct GclRef) == 80, "a .gcl reference is 80 bytes");
_Static_assert(sizeof(struct GclLight) == 48, "a .gcl light is 48 bytes");
_Static_assert(sizeof(struct GclRefName) == 8, "a .gcl reference name is 8 bytes");
_Static_assert(sizeof(struct GclRefId) == 8, "a .gcl reference id is 8 bytes");
_Static_assert(sizeof(struct GclDoor) == 44, "a .gcl door is 44 bytes");

#endif

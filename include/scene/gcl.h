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
#define GCL_FLAG_WATER        0x0010 /* it has water, at GclHeader.water */
#define GCL_FLAG_QUASI        0x0020 /* an interior that behaves like an exterior */

#define GCL_VERSION 9
#define GCL_OLDEST  8 /* read too: nobody in it greets the player */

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
    u32 actors_offset;       /* the placed creatures and NPCs (GclActor); 0: none */
    u32 grid_offset;         /* the path grid they walk along (ai/pathgrid.h); 0: none */
    f32 water;               /* its water's height, with GCL_FLAG_WATER */
    u32 solids_offset;       /* the tree of its solid objects (GclTree); 0: none */
    u32 reserved;
};

/* A placed creature or NPC (tools/converter/actors.py): its collision box,
 * for putting it on the ground as OpenMW's World::adjustPosition does
 * (scene/actorsettle.c), for walking into (scene/cellcollide.c) and for
 * walking with (scene/actors.c); what it can do and how fast, and what it
 * does. The table is a u32 count and the offset of their names' offsets (a
 * u32 each, in the same order; 0 in older packs), then these. */
struct GclActor {
    u32 ref;   /* its index in the placed objects */
    u16 flags; /* GCL_ACTOR_... */
    u8 hello;  /* its Hello setting: how near the player comes before it greets them */
    u8 package_count;
    /* The box's half extents and its center from the creature's origin:
     * scaled as placed, but not turned (cell_actor_box turns them). */
    f32 half[3];
    f32 offset[3];
    /* The reference's own scale (XSCL), what GetScale says. Its matrix is
     * this times what drawing adds (Class::adjustScale): a creature's
     * record's scale; an NPC's race, sideways by its weight and upwards by
     * its height. Moving it keeps those (scene/cellstate.c). */
    f32 scale;
    f32 walk, run, swim, fly; /* its speeds, units a second */
    f32 stride;               /* what its animations' movement is multiplied by */
    u32 packages;             /* its AI packages' offset in the file (GclPackage) */
    f32 fall;                 /* what its speed is multiplied by in the air */
};
/* Traced down onto the ground where it's placed: it neither flies nor swims
 * there. The living move: that's worked out again (scene/actorsettle.c). */
#define GCL_ACTOR_SETTLES 0x0001
/* It starts dead: OpenMW turns a dead actor's collision off once its death
 * has played (Actors::update), and one that starts dead lies there already. */
#define GCL_ACTOR_DEAD  0x0002
#define GCL_ACTOR_BIPED 0x0004
#define GCL_ACTOR_WALKS 0x0008
#define GCL_ACTOR_SWIMS 0x0010
#define GCL_ACTOR_FLIES 0x0020
#define GCL_ACTOR_NPC   0x0040
/* Its box isn't square, or not centered with it: OpenMW turns it with it. */
#define GCL_ACTOR_BOX_TURNS 0x0080
/* It always has something to say to the player (tools/converter/greetings.py):
 * else it never greets them. */
#define GCL_ACTOR_SPEAKS 0x0100

/* An AI package (tools/converter/actorstats.py). An actor's are in a row,
 * the first the one it begins with. */
struct GclPackage {
    u8 kind; /* GCL_PACKAGE_... */
    u8 repeats;
    u8 idles[8]; /* wandering: the chances of idle2 to idle9 */
    u16 hours;
    u16 distance; /* wandering: how far */
    u16 time;     /* the hour it was meant for */
    f32 position[3];
    u32 target; /* offsets in the file of NUL-terminated strings, or 0: whom */
    u32 cell;   /* it follows or what it uses, and the interior that's in */
};
#define GCL_PACKAGE_WANDER   1
#define GCL_PACKAGE_TRAVEL   2
#define GCL_PACKAGE_FOLLOW   3
#define GCL_PACKAGE_ESCORT   4
#define GCL_PACKAGE_ACTIVATE 5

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

/* The tree of a cell's solid objects (tools/converter/solids.py), for
 * scene/celltree.h: those with collision triangles, and the doors without.
 * A box in the world is center + scale x a node's (physics/boxtree.h). */
struct GclTree {
    f32 center[3], scale;
    u32 node_count, solid_count;
    u32 nodes, solids; /* offsets in the file: BoxNode, and CellSolid (scene/cell.h) */
};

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
#define GCL_DOOR_TRAPPED  0x0008 /* actors leave it alone */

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
_Static_assert(sizeof(struct GclActor) == 64, "a .gcl actor is 64 bytes");
_Static_assert(sizeof(struct GclPackage) == 36, "a .gcl AI package is 36 bytes");
_Static_assert(sizeof(struct GclScripted) == 48, "a .gcl scripted object is 48 bytes");
_Static_assert(sizeof(struct GclModel) == 16, "a .gcl model entry is 16 bytes");
_Static_assert(sizeof(struct GclRef) == 80, "a .gcl reference is 80 bytes");
_Static_assert(sizeof(struct GclLight) == 48, "a .gcl light is 48 bytes");
_Static_assert(sizeof(struct GclRefName) == 8, "a .gcl reference name is 8 bytes");
_Static_assert(sizeof(struct GclRefId) == 8, "a .gcl reference id is 8 bytes");
_Static_assert(sizeof(struct GclTree) == 32, "a .gcl tree's header is 32 bytes");
_Static_assert(sizeof(struct GclDoor) == 44, "a .gcl door is 44 bytes");

#endif

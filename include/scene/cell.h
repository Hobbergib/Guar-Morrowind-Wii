/*
 * cell.h - one cell's placed objects (.gcl, docs/formats.md), loaded and drawn.
 *
 * The converter groups a cell's objects by model and precomputes each one's
 * world matrix and bounding sphere. Loading reads the cell file and asks
 * the shared asset cache (scene/assets.h) for every model it uses; drawing
 * skips objects outside the camera's view (frustum culling) and draws each
 * model's copies in a row. Point lights: the converter picks up to seven for each
 * object and gives every light one of GX's slots 0-6 (slot 7 is the sun),
 * so drawing only loads a light when an object needs a different one in
 * its slot, and GX does the lighting per vertex.
 *
 * Memory: the cell file and its tables live in the arena passed to
 * cell_load(); the models and their textures in the asset cache, which the
 * cell holds references to until cell_release(). Reset the arena after
 * that, only while the GPU is idle (the start of a frame).
 */
#ifndef GUAR_SCENE_CELL_H
#define GUAR_SCENE_CELL_H

#include <gccore.h>

#include "ai/pathgrid.h"
#include "core/arena.h"
#include "physics/actorsweep.h"
#include "physics/sweep.h"
#include "scene/model.h"
#include "world/worldstate.h"

typedef struct GclHeader GclHeader;
typedef struct GclModel GclModel;
typedef struct GclRef GclRef;
typedef struct GclLight GclLight;
typedef struct GclRefId GclRefId;
typedef struct GclDoor GclDoor;
typedef struct GclScripted GclScripted;
typedef struct GclRefName GclRefName;
typedef struct GclActor GclActor;
typedef struct GclPackage GclPackage;
typedef struct GclTree GclTree;
typedef struct Actor Actor; /* scene/actors.h */

/* One of a cell's solid objects (scene/celltree.h), as its file has them:
 * its index in the placed objects, and its model's in the cell's models. */
typedef struct CellSolid {
    u16 ref, model;
} CellSolid;

typedef struct Cell {
    u8 *file;
    size_t file_size;
    const GclHeader *header;
    const GclModel *model_table;
    const GclRef *refs; /* as drawn: file_refs, or moved_refs once something moved */
    const GclRef *file_refs;
    GclRef *moved_refs; /* a copy in the cell's arena, made the first time one moves */
    const GclRefId *ref_ids;
    const GclRefName *ref_names; /* per ref: its object's ID (NULL: none) */
    const char *display_name;    /* its name for scripts, as OpenMW's getCellName ("": none) */
    u8 *ref_hidden;              /* per ref: 1 if disabled or deleted (world state) */
    const GclTree *tree;         /* its solid objects', where the file has them; NULL: none */
    CellSolid *moved_solids;     /* those that aren't there any more: as many as the cell has
                                  * objects, with moved_refs */
    int moved_count;
    u32 world_generation; /* the world state's generation last applied (0: never) */
    AssetId *model_ids;   /* one per model_table entry (ASSET_NONE: damaged) */
    int model_count;
    int models_failed; /* these two: cell_count_failures() */
    int missing_textures;
    u32 ref_count;
    const GclLight *lights;
    u32 light_count;
    const GclDoor *doors; /* the doors that lead somewhere, in the cell's file */
    u32 door_count;
    u16 *ref_door;               /* per ref: its door's index + 1, or 0; NULL without doors */
    const GclScripted *scripted; /* the objects with local scripts (script/localscripts.c) */
    u32 scripted_count;
    const GclActor *actors; /* the placed creatures and NPCs */
    u32 actor_count;
    const u32 *actor_names; /* per actor: its name, in the file; NULL: an older pack's */
    u8 *actor_settled;      /* per actor: 1 once put on the ground since the cell loaded
                             * (scene/actorsettle.c) */
    Actor *live;         /* per actor: what it's doing, once shown (scene/actors.c); NULL: none */
    bool actors_refused; /* no room for live: they stand still */
    u16 *ref_actor;      /* per ref: its actor's index + 1, or 0; NULL without actors */
    PathGrid grid;       /* what they walk along */
    bool has_grid;
    bool has_water; /* at this height */
    f32 water;
    GXLightObj *light_objs; /* rebuilt each frame in view space */
    u32 checksum;           /* of the file, when it loaded (cell_intact) */
    f32 max_radius;         /* the biggest placed object's bounding sphere */
    /* Not a cell but someone away from theirs (scene/strays.h): what the
     * world state says has gone to another cell is what's here. */
    bool stray;
    const struct Cell *lit_by; /* the cell whose lights are on it, drawn before it; NULL: its own */
} Cell;

/* What the camera can see: a perspective view, in view space. */
typedef struct Frustum {
    f32 tan_half_x, tan_half_y; /* half the field of view, as tangents */
    f32 near, far;              /* far: beyond it, things are culled */
    f32 clip_far;               /* the projection's far plane (at least far) */
} Frustum;

typedef struct CellDrawStats {
    u32 drawn, culled; /* placed objects */
    u32 triangles;
    u32 clipped_triangles; /* drawn with the GPU's clipping on */
    u32 near_triangles;    /* ...in objects crossing the near plane */
    u32 far_triangles;     /* ...in objects crossing the projection's far plane */
    u32 lit_triangles;     /* triangles times the point lights on them */
    u32 light_loads;       /* lights loaded into GX slots this frame */
    u32 terrain_batches;   /* terrain chunks' texture batches drawn */
} CellDrawStats;

/* True if a sphere (world space) may be in view: it isn't wholly behind
 * one of the four sides through the eye, the near plane, or the far one. */
bool frustum_sees(const Frustum *frustum, Mtx view, const f32 center[3], f32 radius);

/* What a sphere crosses of what the GPU clips against: the near plane,
 * clip_far, the sides (CLIP_ bits; 0: wholly inside, so the GPU needn't
 * clip it). */
#define CLIP_NEAR  1u
#define CLIP_FAR   2u
#define CLIP_SIDES 4u
u32 frustum_clip_planes(const Frustum *frustum, Mtx view, const f32 center[3], f32 radius);

/* Adds triangles drawn with those clip planes to the stats. */
void cell_count_clipped(CellDrawStats *stats, u32 planes, u32 triangles);

/* Loads a cell ("cells/int/seyda neen, census and excise office.gcl") into
 * the arena and asks the asset cache for its models, which load in the
 * background. Returns false, logging why, if the cell file can't be used
 * (then it holds no references). Touches no GX state, so the cell loader's
 * thread calls it. Draw it once cell_assets_complete(); models that failed
 * are logged and left out. */
bool cell_load(Cell *cell, const char *pack_name, Arena *arena);

/* The same with a file that's in memory already, and stays there. */
bool cell_open(Cell *cell, const char *name, void *file, size_t size, Arena *arena);
bool cell_assets_complete(const Cell *cell);

/* Counts the models that failed and the textures missing, once complete. */
void cell_count_failures(Cell *cell);

/* Lets go of the models, once nothing draws the cell (or before it's
 * shown). */
void cell_release(Cell *cell);

bool cell_is_interior(const Cell *cell);

/* Whether the cell's file is as it loaded (the memcheck console command;
 * the asset cache checks the models). */
bool cell_intact(const Cell *cell);

/* Where to start: a door's destination for interiors, or the middle of
 * the objects. yaw: radians, 0 looks along +Y, turning clockwise. */
void cell_start(const Cell *cell, guVector *position, f32 *yaw);

/* The cell's ambient and directional light, as OpenMW sets them for
 * interiors. False when the cell has none of its own (exteriors). */
bool cell_lighting(const Cell *cell, GXColor *ambient, GXColor *light, guVector *toward_light);

/* True for an exterior in a region whose weather has snow or blizzards
 * (Solstheim; the converter decides from the region's weather chances). */
bool cell_snowy(const Cell *cell);

/* The shown objects' triangles (every copy not disabled or deleted, before
 * culling), counting models that are ready to draw. Main loop. */
u32 cell_triangles(const Cell *cell);

/* The cell's fog color and density (0-1), for interiors (AMBI). False for
 * exteriors, whose fog comes from the weather. */
bool cell_fog(const Cell *cell, GXColor *color, f32 *density);

/* Call once a frame before drawing cells: forgets which lights GX holds
 * (cell_draw() loads a light into a slot only when the slot holds another). */
void cell_begin_frame(void);

/* Picks the lights of the cell's that light an object where ref has it now:
 * in each of GX's slots the strongest that reaches it (the converter picks
 * them for what stays where it was placed). */
void cell_light(const Cell *cell, GclRef *ref);

/* Draws the visible objects' solid batches, adding to stats (which the
 * caller clears), and queues those with blended batches. Call for every
 * shown cell, then cell_draw_blended() once, so that glass and other
 * blended things go over every cell's solid ones, farthest first.
 * Wireframe (a debug setting) draws everything here. Call between
 * cell_begin_frame() and model_end(), after model_begin(). */
void cell_draw(const Cell *cell, Mtx view, const Frustum *frustum, CellDrawStats *stats);

/* Brings the cell's objects up to date with the world state
 * (world/worldstate.h), if it changed since the last call: disabled and
 * deleted objects aren't drawn, moved ones are drawn where they are now
 * (the first move copies the placed objects into the cell's arena: 80
 * bytes each); those moved to another cell (WS_ELSEWHERE) aren't drawn (a
 * creature or NPC is in a cell of its own there: scene/strays.h).
 * Other moved objects keep their cell and their lights for now (actors get
 * the nearest: scene/actors.c).
 * Main loop, before drawing; scene/cellstate.c. */
void cell_apply_world_state(Cell *cell, Arena *arena);

/* The placed objects as they are now, to write to: a copy of the file's,
 * made in the cell's arena the first time. NULL if there's no room. */
GclRef *cell_moved_refs(Cell *cell, Arena *arena);

/* A placed object's identity, model pack name, and sphere (as drawn), or
 * NULL if there's no such object. */
const char *cell_ref_info(const Cell *cell, u32 index, WorldRef *ref, f32 center[3], f32 *radius);

/* Where a placed object is now: where a creature or NPC has walked to, else
 * its world-state placement if moved, else the cell's, worked back from its
 * matrix. */
void cell_ref_placement(const Cell *cell, u32 index, WorldPlacement *out);

/* OpenMW's rotation for a placed object, as a matrix (world = m x local):
 * rot as DATA has it; actors turn about Z only; inverse: the order SetAngle
 * x, y and z use. scene/cellstate.c. */
void cell_rotation(const f32 rot[3], bool actor, bool inverse, f32 m[3][3]);

/* Where the cell file placed the object, whatever the world state says. */
void cell_ref_file_placement(const Cell *cell, u32 index, WorldPlacement *out);

/* One placed object's collision triangles inside the box lo..hi (world
 * units), relative to origin, as it's placed now: at most max into out.
 * scene/cellcollide.c. */
int cell_ref_collision(const Cell *cell, u32 index, const f32 lo[3], const f32 hi[3],
                       const f32 origin[3], PhysTri *out, int max);

/* The nearest shown object whose bounding sphere the line from eye along
 * dir (a unit vector) passes through; a sphere around the eye counts at its
 * center. False if none. */
bool cell_pick(const Cell *cell, const guVector *eye, const guVector *dir, f32 *distance,
               u32 *index);

/* The door placed object ref is, if it leads somewhere; else NULL. */
const GclDoor *cell_door(const Cell *cell, u32 ref);

/* The creature or NPC placed object ref is: its index in cell->actors, or
 * -1. */
int cell_actor(const Cell *cell, u32 ref);

/* The name of the cell's actor of that index ("Fargoth"), or "". */
const char *cell_actor_name(const Cell *cell, int actor);

/* Which model draws a placed object: an index into model_ids, or -1. */
int cell_ref_model(const Cell *cell, u32 ref);

/* A string in the cell's file (a door's names). */
const char *cell_string(const Cell *cell, u32 offset);

/* What a line meets in a cell (cell_ray). */
typedef struct CellRayHits {
    bool hit; /* the nearest placed object */
    u32 ref;
    f32 distance;
    bool door_hit; /* the nearest door, which may be behind the nearest object */
    u32 door_ref;
    f32 door_distance;
} CellRayHits;

/* The nearest of the cell's placed objects whose collision the line from
 * from along dir (a unit vector) meets within max units, and the nearest
 * door, in one pass. A door whose model has no collision counts where the
 * line goes into its sphere (ray_hits_sphere). scene/cellcollide.c. */
void cell_ray(const Cell *cell, const f32 from[3], const f32 dir[3], f32 max, CellRayHits *out);

/* How far along the line the nearest of the cell's placed objects' collision
 * is, or max: for an actor's AI (scene/actorworld.h). Doors count only if
 * asked for, and only by their collision. scene/cellcollide.c. */
f32 cell_nearest(const Cell *cell, const f32 from[3], const f32 dir[3], f32 max, bool doors);

/* The same of one placed object alone, as it's placed now. */
f32 cell_ref_nearest(const Cell *cell, u32 index, const f32 from[3], const f32 dir[3], f32 max);

/* For finding why something can't be faced: logs each of the cell's
 * placed objects whose sphere the line crosses within max, with its model,
 * whether it's a door, and where the line hits its collision (or why not).
 * Returns how many. scene/cellcollide.c. */
int cell_log_ray(const Cell *cell, const f32 from[3], const f32 dir[3], f32 max);

/* A creature's collision box turned by yaw (radians, clockwise): half its
 * size, and its center from the creature's origin. One that turns with it
 * is the box round it turned (docs/status.md). scene/cellcollide.c. */
void cell_actor_box(const GclActor *actor, f32 yaw, f32 half[3], f32 offset[3]);

/* The cell's creatures' collision boxes (physics/actorsweep.h) reaching
 * into the box lo..hi, relative to origin: at most max into out; returns
 * how many. Hidden ones, the dead, those without a box and the one at index
 * except (-1: none) are left out. yaw: they're wanted as a body turned so
 * far sees them (0: as the world has them): turned back by it round origin.
 * scene/cellcollide.c. */
int cell_collect_actors(const Cell *cell, const f32 lo[3], const f32 hi[3], const f32 origin[3],
                        f32 yaw, int except, PhysBox *out, int max);

/* The cell's placed objects' collision triangles inside the box lo..hi
 * (world units), relative to origin, for walking (physics/sweep.h): at most
 * max into out; returns how many. Objects the world state hides are left
 * out; moved ones are where they are now. Models still loading have none
 * yet. scene/cellcollide.c. */
int cell_collect_collision(const Cell *cell, const f32 lo[3], const f32 hi[3], const f32 origin[3],
                           PhysTri *out, int max);

/* For finding holes in the floor: logs each triangle of the cell's placed
 * objects' collision right under (x, y), from z + 16 down to 2048 below,
 * with its model and height. Returns how many. Memory: 256 triangles at a
 * time, .bss (9 KB). scene/cellcollide.c. */
int cell_log_below(const Cell *cell, f32 x, f32 y, f32 z);

/* Draws the queued blended objects of every cell, farthest first (by their
 * bounding spheres' centers). Up to 2048 a frame (.bss, 32 KB). */
void cell_draw_blended(Mtx view, CellDrawStats *stats);

#endif

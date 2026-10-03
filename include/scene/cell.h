/*
 * cell.h - one cell's placed objects (.gcl, docs/formats.md), loaded and drawn.
 *
 * The converter groups a cell's objects by model and precomputes each one's
 * world matrix and bounding sphere. Loading reads the cell file and every
 * model it uses, sharing textures between them; drawing skips objects
 * outside the camera's view (frustum culling) and draws each model's
 * copies in a row. Point lights: the converter picks up to seven for each
 * object and gives every light one of GX's slots 0-6 (slot 7 is the sun),
 * so drawing only loads a light when an object needs a different one in
 * its slot, and GX does the lighting per vertex.
 *
 * Memory: everything lives in the arena passed to cell_load(): the cell
 * file, the models, their textures (each loaded once), and the tables.
 * Reset the arena to unload the cell, only while the GPU is idle (the start
 * of a frame).
 */
#ifndef GUAR_SCENE_CELL_H
#define GUAR_SCENE_CELL_H

#include <gccore.h>

#include "core/arena.h"
#include "scene/model.h"

typedef struct GclHeader GclHeader;
typedef struct GclModel GclModel;
typedef struct GclRef GclRef;
typedef struct GclLight GclLight;

typedef struct Cell {
    u8 *file;
    size_t file_size;
    const GclHeader *header;
    const GclModel *model_table;
    const GclRef *refs;
    Model *models;    /* one per model_table entry */
    u8 *model_loaded; /* false: its copies aren't drawn */
    int model_count;
    int models_failed;
    int missing_textures;
    u32 ref_count;
    const GclLight *lights;
    u32 light_count;
    GXLightObj *light_objs; /* rebuilt each frame in view space */
    Arena *arena;           /* for wireframes, made when first wanted */
    u8 *wireframe_tried;    /* per model */
    u32 checksum;           /* of the file, when it loaded (cell_intact) */
} Cell;

/* What the camera can see: a perspective view, in view space. */
typedef struct Frustum {
    f32 tan_half_x, tan_half_y; /* half the field of view, as tangents */
    f32 near, far;
} Frustum;

typedef struct CellDrawStats {
    u32 drawn, culled; /* placed objects */
    u32 triangles;
    u32 light_loads;     /* lights loaded into GX slots this frame */
    u32 terrain_batches; /* terrain chunks' texture batches drawn */
} CellDrawStats;

/* True if a sphere (world space) may be in view: it isn't wholly behind
 * one of the four sides through the eye, the near plane, or the far one. */
bool frustum_sees(const Frustum *frustum, Mtx view, const f32 center[3], f32 radius);

/* Loads a cell ("cells/int/seyda neen, census and excise office.gcl") and
 * its models' files, in pack order, and lists their textures in cache (in
 * the same arena). Returns false, logging why, if the cell file can't be
 * used; models that fail to load are logged and left out. Then, after
 * texture_cache_load(), cell_take_textures() gives the models their
 * textures. */
bool cell_load(Cell *cell, const char *pack_name, Arena *arena, TextureCache *cache);
void cell_take_textures(Cell *cell, TextureCache *cache);

bool cell_is_interior(const Cell *cell);

/* Whether the cell's file and its models are as they loaded (the memcheck
 * console command). Counts the changed models; names the first, if any. */
bool cell_intact(const Cell *cell, int *changed_models, const char **first_changed);

/* Where to start: a door's destination for interiors, or the middle of
 * the objects. yaw: radians, 0 looks along +Y, turning clockwise. */
void cell_start(const Cell *cell, guVector *position, f32 *yaw);

/* The cell's ambient and directional light, as OpenMW sets them for
 * interiors. False when the cell has none of its own (exteriors). */
bool cell_lighting(const Cell *cell, GXColor *ambient, GXColor *light, guVector *toward_light);

/* The cell's fog color and density (0-1), for interiors (AMBI). False for
 * exteriors, whose fog comes from the weather. */
bool cell_fog(const Cell *cell, GXColor *color, f32 *density);

/* Call once a frame before drawing cells: forgets which lights GX holds
 * (cell_draw() loads a light into a slot only when the slot holds another). */
void cell_begin_frame(void);

/* Draws one pass of the visible objects, adding to stats (which the caller
 * clears; objects are counted in the solid pass). Draw MODEL_PASS_SOLID for
 * every cell in view, then MODEL_PASS_BLENDED, so that glass and other
 * blended objects go over every cell's solid ones. Wireframe (a debug
 * setting) draws everything in the solid pass. Call between model_begin()
 * and model_end(). */
void cell_draw(const Cell *cell, Mtx view, const Frustum *frustum, ModelPass pass,
               CellDrawStats *stats);

#endif

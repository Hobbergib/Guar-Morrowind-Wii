/*
 * model.h - drawing converted models (.gmd, docs/formats.md).
 *
 * A model is one file the converter has flattened: vertex arrays, and one
 * display list per material ("batch"). Loading reads the file and its
 * textures into an arena; drawing sets up GX for each batch and calls its
 * display list.
 *
 * Memory: everything a model uses (the file, its textures, the texture
 * objects) lives in the arena passed to model_load(), so the model is freed
 * by resetting that arena. Only reset it when the GPU is done with the
 * model: video_end_frame() waits for the GPU, so the start of a frame is
 * safe.
 *
 * Models that share an arena can share their textures through a
 * TextureCache in the same arena: a cell loads each texture once, however
 * many of its models use it. Loading many models goes fastest in pack
 * order (core/gamedata.h), in steps:
 *   model_load_file(...)          each model, in pack order
 *   model_want_textures(...)      each model: lists its textures in the cache
 *   texture_cache_load(...)       reads every listed texture, in pack order
 *   model_take_textures(...)      each model: its texture objects
 * model_load() does all four for one model.
 *
 * Drawing:
 *   model_set_lighting(...);          optional: the cell's light (default:
 *                                     a fixed sun and grey ambient)
 *   model_begin(projection, view);    once per frame, before any 2D drawing
 *   model_draw(&model, view, world);  for each copy (world NULL: identity)
 *   model_end();                      restores state the 2D code expects
 *
 * Morrowind is Z-up, and so is world space here.
 */
#ifndef GUAR_SCENE_MODEL_H
#define GUAR_SCENE_MODEL_H

#include <stddef.h>

#include <gccore.h>

#include "core/arena.h"

typedef struct GmdHeader GmdHeader;
typedef struct GmdBatch GmdBatch;
typedef struct TextureCacheEntry TextureCacheEntry;

typedef struct TextureCache {
    TextureCacheEntry *entries;
    int count, capacity;
    int loaded_count; /* entries before this one are loaded (or tried) */
} TextureCache;

/* Room for capacity textures, from the arena the models load into. */
bool texture_cache_init(TextureCache *cache, Arena *arena, int capacity);

/* Lists a texture to load, named by a length byte then the name (as model
 * files store them; the name must stay in memory while the cache is used).
 * Does nothing if it's listed already or the cache is full. */
void texture_cache_want(TextureCache *cache, const u8 *name);

/* Reads every texture listed since the last call, in pack order. */
void texture_cache_load(TextureCache *cache, Arena *arena);

typedef struct Model {
    u8 *file;
    size_t file_size;
    const GmdHeader *header;
    const GmdBatch *batches;
    GXTexObj *textures; /* one per texture name; unusable if !texture_loaded[i] */
    u8 *texture_loaded;
    u8 *texture_repeats; /* power-of-two sizes, which GX can repeat */
    int missing_textures;
    u8 *wireframe; /* GX_LINES display list, built on first use (or NULL) */
    u32 wireframe_size;
    u32 checksum;     /* of the file, when it loaded (model_intact) */
    u32 names_offset; /* where the texture names start in the file */
} Model;

/* A texture, named as for texture_cache_want(): from the cache if it's
 * there (loading it now if it's listed but not loaded yet), otherwise read
 * now and added to it if there's room. cache may be NULL. user names what
 * wants it, for the log; a missing texture is logged once. */
bool model_load_texture(TextureCache *cache, const u8 *name, Arena *arena, GXTexObj *obj,
                        bool *repeats, const char *user);

/* Loads a model ("meshes/o/barrel.gmd") and the textures it names, from
 * the pack or loose files (core/gamedata.h). Returns false, logging
 * why, if the model can't be used; missing textures are drawn untextured.
 * cache (or NULL) shares textures with models loaded before it. Main loop
 * only: it sends GX commands. */
bool model_load(Model *model, const char *relative, Arena *arena, TextureCache *cache);

/* model_load() in steps, for loading many models (see the top): the file
 * alone (false, logged, if it can't be used), the textures it wants, and
 * then, once the cache has loaded them, its texture objects. These don't
 * touch GX, so another thread may call them (the cell loader); the main
 * loop calls model_forget_gpu_caches() before drawing what they loaded. */
bool model_load_file(Model *model, const char *relative, Arena *arena);
void model_want_textures(const Model *model, TextureCache *cache);
void model_take_textures(Model *model, TextureCache *cache, Arena *arena, const char *user);

/* New data may sit where old data was: drops the GPU's vertex and texture
 * caches. Main loop only (it sends GX commands); model_load() calls it. */
void model_forget_gpu_caches(void);

/* False when the loaded file has changed in memory since it loaded, which
 * nothing should do (the memcheck console command). */
bool model_intact(const Model *model);

int model_batch_count(const Model *model);
int model_texture_count(const Model *model);
u32 model_triangle_count(const Model *model);

/* The model's bounding sphere, in its own space. */
void model_bounds(const Model *model, guVector *center, f32 *radius);

/* Registers the render debug settings: render.textures, render.lighting,
 * and render.fog (all on by default; "set render.fog 0" turns fog off), and
 * render.wireframe (off). Call before settingsfile_load(). */
void model_init(void);

/* Wireframe (render.wireframe): every triangle's edges as unlit lines. The
 * lines are made from the model's display lists the first time they're
 * needed, into the arena (about 12 bytes per triangle). */
bool model_wireframe_wanted(void);
bool model_textures_wanted(void);
bool model_lighting_wanted(void);
bool model_build_wireframe(Model *model, Arena *arena);
void model_draw_wireframe(const Model *model, Mtx view, Mtx world);

/* Fog for the next model_begin(): linear in eye-space distance, none
 * before start, all color at end. near and far must match the projection.
 * Edges of the screen get GX's range adjustment, so turning doesn't change
 * how foggy things look. model_clear_fog() turns it off. */
void model_set_fog(f32 start, f32 end, f32 near, f32 far, GXColor color);
void model_clear_fog(void);

/* The light for the next model_begin(): ambient, plus one directional light
 * of the given color shining from the direction toward_light (world space). */
void model_set_lighting(GXColor ambient, GXColor light, guVector toward_light);
void model_reset_lighting(void);
/* The point lights (GX_LIGHT0-6, loaded by the caller) that light the next
 * models drawn, as a mask. model_begin() clears it; the sun is GX_LIGHT7. */
void model_set_point_lights(u8 mask);
/* The ambient light model_set_lighting() set (terrain lights with it too). */
GXColor model_ambient(void);

void model_begin(Mtx44 projection, Mtx view);
/* Draws the model placed by world (rotation, uniform scale, translation;
 * NULL: as it is). */
void model_draw(const Model *model, Mtx view, Mtx world);

/* Scenes draw in two passes: everything that writes depth (opaque and
 * alpha-tested batches) first, then the purely blended batches, so glass
 * and effects blend over every solid object, not just their own model's. */
typedef enum ModelPass { MODEL_PASS_ALL, MODEL_PASS_SOLID, MODEL_PASS_BLENDED } ModelPass;
void model_draw_pass(const Model *model, Mtx view, Mtx world, ModelPass pass);
/* True when the model has batches in that pass. */
bool model_has_pass(const Model *model, ModelPass pass);
void model_end(void);

/* Display lists called since the last call, which resets the count. The
 * debug overlay calls it once a frame. */
u32 model_take_draw_calls(void);

#endif

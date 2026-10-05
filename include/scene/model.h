/*
 * model.h - drawing converted models (.gmd, docs/formats.md).
 *
 * A model is one file the converter has flattened: vertex arrays, and one
 * display list per material ("batch"). The shared asset cache
 * (scene/assets.h) reads the file and its textures; model_parse() checks
 * the file and points a Model at it. Drawing sets up GX for each batch and
 * calls its display list.
 *
 * Drawing:
 *   model_set_lighting(...);          optional: the cell's light (default:
 *                                     a fixed sun and grey ambient)
 *   model_begin(projection, view);    once per frame, before any 2D drawing
 *   model_draw(model, view, world);   for each copy (world NULL: identity)
 *   model_end();                      restores state the 2D code expects
 *
 * Morrowind is Z-up, and so is world space here.
 */
#ifndef GUAR_SCENE_MODEL_H
#define GUAR_SCENE_MODEL_H

#include <stddef.h>

#include <gccore.h>

#include "core/arena.h"

/* A model or texture in the shared asset cache (scene/assets.h). */
typedef u16 AssetId;
#define ASSET_NONE 0xFFFF

typedef struct GmdHeader GmdHeader;
typedef struct GmdBatch GmdBatch;

typedef struct Model {
    u8 *file;
    u32 file_size;
    const GmdHeader *header;
    const GmdBatch *batches;
    const AssetId *texture_ids; /* one per texture, written over the names */
} Model;

/* Checks a .gmd file in memory and points model at it. False, logged with
 * name, if it can't be used. Then each texture's name goes to want(), and
 * the ids it returns replace the names in the file (written in place: each
 * name takes at least two bytes). Touches no GX state, so any thread may
 * call it. */
bool model_parse(Model *model, u8 *file, u32 size, const char *name,
                 AssetId (*want)(const char *texture, void *ctx), void *ctx);

/* The file moved (the asset cache slides files together): points the model
 * at its new place. */
void model_rebase(Model *model, u8 *file);

/* New data may sit where old data was: drops the GPU's vertex and texture
 * caches. Main loop only (it sends GX commands). */
void model_forget_gpu_caches(void);

int model_batch_count(const Model *model);
int model_texture_count(const Model *model);
u32 model_triangle_count(const Model *model);

/* A node of a model's collision tree: a box in the model's 16-bit position
 * steps; a leaf (count > 0) holds count triangles from first; an inner node's
 * children are the next node and node first. */
typedef struct CollisionNode {
    s16 min[3], max[3];
    u16 first, count;
} CollisionNode;

/* A model's collision (its .gmd's collision section, docs/formats.md):
 * vertex v is at center + scale x vertices[v], in the model's own space. The
 * pointers last until the asset cache moves the file (the start of the next
 * frame), so look them up each frame. */
typedef struct ModelCollision {
    f32 center[3], scale;
    f32 sphere_center[3], sphere_radius;
    const s16 (*vertices)[3];
    const u16 (*triangles)[3];
    const CollisionNode *nodes; /* node 0 is the root */
    u32 vertex_count, triangle_count, node_count;
} ModelCollision;

/* False if the model has no collision (nothing collides, or the converter
 * left it out: tools/converter/collision.py). */
bool model_collision(const Model *model, ModelCollision *out);

/* The model's bounding sphere, in its own space. */
void model_bounds(const Model *model, guVector *center, f32 *radius);

/* Registers the render debug settings: render.textures, render.lighting,
 * render.point_lights, render.max_point_lights, render.culling (objects outside the view skipped),
 * render.clipping (the GPU clips what crosses the view's edges),
 * render.geometry (models' triangles; off sends only their state), and
 * render.fog (all on by default; "set render.fog 0" turns
 * fog off), and render.wireframe and render.blend_cutouts (off). Call before
 * settingsfile_load(). */
void model_init(void);

/* Wireframe (render.wireframe): every triangle's edges as unlit lines,
 * made from the model's display lists into the arena (about 12 bytes per
 * triangle; scene/wireframe.h keeps them). False if the model has no
 * triangles or the arena has no room. */
bool model_wireframe_wanted(void);
bool model_textures_wanted(void);
bool model_lighting_wanted(void);
/* How many lamps and fires may light one object: render.max_point_lights,
 * or 0 with render.point_lights off. */
int model_point_lights_max(void);
bool model_culling_wanted(void); /* render.culling: objects outside the view are skipped */

/* The GPU's clipping for what's drawn next: off for things wholly inside
 * the view (it costs a lot on the Wii), on for what crosses an edge. Off
 * stays off with render.clipping off. model_begin() turns it on. */
void model_set_clipping(bool on);
bool model_build_wireframe(const Model *model, Arena *arena, u8 **list, u32 *size);
void model_draw_wireframe(const Model *model, u8 *list, u32 size, Mtx view, Mtx world);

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

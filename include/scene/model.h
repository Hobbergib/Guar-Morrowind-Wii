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
 * Drawing:
 *   model_begin(projection, view);   once per frame, before any 2D drawing
 *   model_draw(&model, view, &pos); for each model (pos NULL: the origin)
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

typedef struct Model {
    u8 *file;
    size_t file_size;
    const GmdHeader *header;
    const GmdBatch *batches;
    GXTexObj *textures; /* one per texture name; unusable if !texture_loaded[i] */
    u8 *texture_loaded;
    u8 *texture_repeats; /* power-of-two sizes, which GX can repeat */
    int missing_textures;
} Model;

/* Loads a model ("meshes/o/barrel.gmd") and the textures it names, from
 * the pack or loose files (core/gamedata.h). Returns false, logging
 * why, if the model can't be used; missing textures are drawn untextured. */
bool model_load(Model *model, const char *relative, Arena *arena);

int model_batch_count(const Model *model);
int model_texture_count(const Model *model);
u32 model_triangle_count(const Model *model);

/* The model's bounding sphere, in its own space. */
void model_bounds(const Model *model, guVector *center, f32 *radius);

void model_begin(Mtx44 projection, Mtx view);
/* Draws the model with its origin at position (NULL: the world origin). */
void model_draw(const Model *model, Mtx view, const guVector *position);
void model_end(void);

/* Display lists called since the last call, which resets the count. The
 * debug overlay calls it once a frame. */
u32 model_take_draw_calls(void);

#endif

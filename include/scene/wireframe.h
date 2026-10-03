/*
 * wireframe.h - models' triangle edges as lines (the render.wireframe debug
 * setting).
 *
 * A model's lines are made from its display lists the first time it's
 * drawn that way (about 12 bytes per triangle) and kept, by a key that
 * names the model. When the buffer fills up, they're all dropped at the
 * start of the next frame and made again as they're drawn.
 *
 * Memory: one buffer of WIREFRAME_BUFFER_SIZE from the heap, taken the
 * first time anything is drawn as a wireframe, and kept.
 */
#ifndef GUAR_SCENE_WIREFRAME_H
#define GUAR_SCENE_WIREFRAME_H

#include <gccore.h>

#include "scene/model.h"

#define WIREFRAME_BUFFER_SIZE (4 * 1024 * 1024)

/* Main loop, once a frame before drawing (the GPU is idle): drops the lines
 * if the buffer filled up. */
void wireframe_begin_frame(void);

/* The model's lines, made now if they aren't yet; key names the model (its
 * name's hash: assets_key()). False if they don't fit this frame. */
bool wireframe_lines(const Model *model, u64 key, u8 **list, u32 *size);

#endif

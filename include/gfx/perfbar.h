/*
 * perfbar.h - the on-screen frame-time graph: the last two seconds of
 * frames, one column each, newest on the right, two framebuffer pixels wide
 * (on the pixel grid, like the overlay's text).
 *
 * Reading it (PERFBAR_PER_MS canvas units up per millisecond):
 *   blue    CPU time that frame
 *   orange  time spent waiting for the GPU, on top
 *   white line   16.7 ms: the budget for 60 fps
 *   gold line    33.3 ms: the budget for 30 fps
 * A column taller than the graph is cut off at the top.
 *
 * Memory: the history (core/framegraph.h, about 1 KB), static.
 */
#ifndef GUAR_GFX_PERFBAR_H
#define GUAR_GFX_PERFBAR_H

#include <gccore.h>

#include "core/framegraph.h"

#define PERFBAR_MS     40.0f /* the graph's height, in milliseconds */
#define PERFBAR_PER_MS 1.2f
#define PERFBAR_HEIGHT (PERFBAR_MS * PERFBAR_PER_MS)

/* Records the last completed frame (core/frametime.h). Once a frame. */
void perfbar_record(void);

/* The history: for min, average and max. */
const FrameGraph *perfbar_history(void);

/* The graph's width in canvas units (more in 16:9: whole pixels). */
f32 perfbar_width(void);

/* Draws the graph with its top-left corner at (x, y) in UI canvas
 * coordinates. Call between draw2d_begin() and video_end_frame(). */
void perfbar_draw(f32 x, f32 y);

#endif

/*
 * perfbar.h - on-screen frame-time bar.
 *
 * Reading it (left to right, 6 pixels per millisecond):
 *   blue    CPU time this frame
 *   orange  time spent waiting for the GPU
 *   white tick   16.7 ms: the budget for 60 fps
 *   gold tick    33.3 ms: the budget for 30 fps
 *   white line   the worst frame of the last second
 *   red box on the right: a frame missed a refresh in the last second
 */
#ifndef GUAR_GFX_PERFBAR_H
#define GUAR_GFX_PERFBAR_H

#include <gccore.h>

/* Draws the bar with its top-left corner at (x, y) in UI canvas coordinates.
 * Call between draw2d_begin() and video_end_frame(). */
void perfbar_draw(f32 x, f32 y);

#endif

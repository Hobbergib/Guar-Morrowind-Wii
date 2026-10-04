/*
 * pointer.h - turns raw Wii Remote aim into a steady on-screen pointer.
 *
 * The remote finds the screen by watching the sensor bar's two lights with
 * its camera. Near the screen edges one light leaves the camera's view and
 * tracking gets shaky or drops for a moment. That's normal Wii behavior, so
 * this filter:
 *
 *   - keeps following the aim past the screen edges (the cursor is shown at
 *     the edge, and pointer-look keeps turning),
 *   - holds the last position for a short grace period when tracking drops,
 *   - smooths small jitter.
 *
 * Plain C with no libogc dependency, so it can be unit-tested on a PC
 * (see tests/host/).
 */
#ifndef GUAR_INPUT_POINTER_H
#define GUAR_INPUT_POINTER_H

#include <stdbool.h>

typedef struct PointerState {
    bool valid;     /* tracking, or within the grace period after losing it */
    bool on_screen; /* the aim is inside the canvas */
    float x, y;     /* smoothed aim in canvas coordinates; may lie past the edges */
    float lost_ms;  /* time in a row without tracking */
} PointerState;

/* Tuning shared by every pointer. input.c registers these as settings
 * ("pointer.*"), so they can be changed from the console. */
typedef struct PointerTuning {
    float smoothing; /* 0..1 per 60th of a second; higher is snappier but noisier */
    float deadzone;  /* pixels; ignore jitter smaller than this */
    float grace;     /* ms to hold the last position after tracking drops */
    float overshoot; /* furthest tracked past an edge, as a fraction of the canvas */
} PointerTuning;

PointerTuning *pointer_tuning(void);

void pointer_init(PointerState *p);

/*
 * Feed one frame. tracking: whether the remote sees the sensor bar.
 * x, y: where it aims, in canvas coordinates, not limited to the screen.
 * left/right/top/bottom: the canvas edges. dt: the frame's length in
 * seconds, so the cursor moves alike at any frame rate.
 */
void pointer_update(PointerState *p, bool tracking, float x, float y, float left, float right,
                    float top, float bottom, float dt);

#endif

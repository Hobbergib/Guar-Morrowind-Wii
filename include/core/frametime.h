/*
 * frametime.h - measures every frame, so performance problems show up the
 * moment they are introduced.
 *
 * Each frame is split into:
 *   cpu  - the game's own work: input, logic, and issuing draw commands
 *   gpu  - waiting afterwards for the GPU to finish drawing
 * cpu + gpu is the "busy" time. It has to stay under the frame budget
 * (33.3 ms for 30 fps, 16.7 ms for 60 fps); the rest of the frame is spent
 * waiting for the TV's vertical refresh.
 *
 * A smooth game needs the *worst* frames to fit, not the average, so the
 * worst busy time and the number of missed refreshes over the last
 * FRAMETIME_WINDOW frames are tracked too.
 */
#ifndef GUAR_CORE_FRAMETIME_H
#define GUAR_CORE_FRAMETIME_H

#include <gctypes.h>

#define FRAMETIME_WINDOW 60 /* frames of history (one second at 60 Hz) */

typedef struct FrameTimes {
    f32 cpu_ms;
    f32 gpu_ms;
    f32 busy_ms;       /* cpu_ms + gpu_ms */
    f32 frame_ms;      /* start of the previous frame to the start of this one */
    f32 worst_busy_ms; /* highest busy_ms in the window */
    int missed;        /* frames in the window that took more than one refresh */
} FrameTimes;

/* refresh_hz: the TV's refresh rate (see video_refresh_hz()). */
void frametime_init(f32 refresh_hz);

/* How many refreshes a frame is meant to last (2 for 30 fps at 60 Hz). */
void frametime_set_refreshes(int refreshes);

void frametime_begin(void);    /* start of a frame, right after the vertical refresh */
void frametime_cpu_done(void); /* CPU work issued; about to wait for the GPU */
f32 frametime_so_far(void);    /* ms since this frame began */
void frametime_gpu_done(void); /* GPU finished drawing */

/* Timings of the last completed frame. */
const FrameTimes *frametime_get(void);

#endif

/*
 * video.h - video output and GX setup.
 */
#ifndef GUAR_GFX_VIDEO_H
#define GUAR_GFX_VIDEO_H

#include <gccore.h>

void video_init(void);

/* Logs the video mode: lines, interlaced or progressive, refresh rate,
 * shape, and whether 480p could be had (once the log is up). */
void video_log_mode(void);

/* Sets up the GPU state that's only set at start-up (and the GX_Init()
 * defaults no drawing code changes) again: the gxreset console command, to
 * test whether something left the GPU in a bad state. */
void video_restore_state(void);

void video_begin_frame(void);
void video_end_frame(void);

/* Called at the end of every frame once the GPU has finished drawing, before
 * waiting for the TV's refresh: for reading the GPU's performance counters
 * over just the frame's work (scene/perfprobe.h). NULL for none. */
void video_set_gpu_done_hook(void (*hook)(void));

/* Called at the end of each frame, once everything to draw is sent, while
 * the GPU still draws: work that isn't for this frame's picture can be done
 * meanwhile. It counts as the CPU's part of the frame. */
void video_set_meanwhile_hook(void (*hook)(void));

const GXRModeObj *video_mode(void);

/* The TV's refresh rate: 50 for PAL 50 Hz, otherwise 60. */
f32 video_refresh_hz(void);

/* The world (the cell page) runs at video.world_fps (60 by default: 1
 * refresh a frame, 50 fps at 50 Hz; 30 is 2 refreshes a frame), so its
 * frames come at an even pace instead of switching between 60 and 30;
 * other pages at the TV's rate. Main loop, once a frame. */
void video_set_in_world(bool in_world);

/* Refreshes each frame is shown for (at least: a slow frame takes more),
 * and the time that makes: for movement and the frame timer. */
int video_refreshes_per_frame(void);
f32 video_frame_seconds(void);

/* How long the last frame really took, in whole refreshes (at least the
 * planned ones, at most 6: 0.1 s): a frame that missed its refresh counts
 * twice. For moving the world on, as OpenMW steps by the real frame time. */
f32 video_elapsed_seconds(void);

/* The fail-safe (video.fallback_30, core/framepace.h): at 60 fps in the
 * world, frames that keep taking longer than a refresh switch to an even
 * 30 until there's room again. Main loop, once a frame, with the last
 * frame's work (busy) and length, before video_refreshes_per_frame(). */
void video_pace(f32 busy_ms, f32 frame_ms);
bool video_fallen_back(void); /* at 30 because of it */

/* True when the console is set to 16:9 in the Wii settings. Output stays
 * 640 pixels wide; the TV stretches it (anamorphic widescreen). */
bool video_is_widescreen(void);

/* The color the next frames start from (behind everything drawn). 3D pages
 * set their fog color; video_reset_clear_color() goes back to the default. */
void video_set_clear_color(GXColor color);
void video_reset_clear_color(void);

/* The vertical copy filter (deflicker) softens text. Sharp mode disables it,
 * which usually looks best in 480p; interlaced output may flicker without it. */
void video_set_sharp_copy(bool sharp);

#endif

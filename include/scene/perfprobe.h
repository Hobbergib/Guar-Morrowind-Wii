/*
 * perfprobe.h - the perf console command: measures where the cell page's
 * frame time goes, to choose how to make a heavy place (Raven Rock) fast
 * enough from numbers rather than guesses.
 *
 * "perf" closes the console, waits for loading to finish, holds the camera
 * and everyone in view still, and draws the same view several ways, 30 frames each after 10 to
 * settle: as it is, then without point lights, without any lighting,
 * without textures, in a quarter of the pixels (the view drawn at half the
 * width and height: same vertices, a quarter of the pixel work), without
 * fog, without the GPU's clipping at the view's edges, without the
 * land, with objects sending their state but no triangles ("state only":
 * what's left is the CPU's own work), without placed objects, and at half
 * the view distance, snowy regions' too (each a debug setting, put back
 * afterwards). For each it reports the average busy time (CPU + GPU),
 * the CPU and GPU parts, the worst frame, and what was drawn. CPU time
 * includes waiting when the GPU's command queue is full, so a GPU-bound
 * frame shows some of its cost there.
 *
 * It also reads the GPU's four counters that GX_InitXfRasMetric() sets up,
 * from the start of each frame until the GPU is done: its clock (a check of
 * the 243 MHz conversion), how long the rasterizer was busy, and how long
 * the transform unit waited for input (the CPU's commands, vertex data) or
 * for the pixel stages behind it. (The first version read
 * GX_SetGPMetric()'s selectable counter, and gave numbers that didn't add
 * up on the Wii.) Dolphin reads 0 for all of them.
 *
 * Results go to the console (reopened at the end) and the log.
 *
 * Memory: under 1 KB of results in .bss.
 */
#ifndef GUAR_SCENE_PERFPROBE_H
#define GUAR_SCENE_PERFPROBE_H

#include <stdbool.h>

/* Registers the command. Call after video_init(). */
void perfprobe_init(void);

/* Main loop, every frame on the cell page, before anything draws (the GPU
 * is idle). */
void perfprobe_frame(void);

/* Main loop, every frame on other pages: stops a measurement, putting the
 * settings back. */
void perfprobe_stop(void);

/* Whether a measurement is waiting for loading or running (autotest's
 * "wait perf"). */
bool perfprobe_busy(void);

#endif

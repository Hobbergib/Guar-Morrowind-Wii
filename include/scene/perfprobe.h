/*
 * perfprobe.h - the perf console command: measures where the cell page's
 * frame time goes, to choose how to make a heavy place (Raven Rock) fast
 * enough from numbers rather than guesses.
 *
 * "perf" closes the console, waits for loading to finish, holds the camera
 * still, and draws the same view several ways, 30 frames each after 10 to
 * settle: as it is, then without point lights, without any lighting,
 * without textures, without the land, without placed objects, and at half
 * the view distance (each a debug setting, put back afterwards). For each it
 * reports the average busy time (CPU + GPU), the CPU and GPU parts, the
 * worst frame, and what was drawn. CPU time includes waiting when the GPU's
 * command queue is full, so a GPU-bound frame shows some of its cost there.
 *
 * With everything drawn it also reads the GPU's performance counters
 * (GX_SetGPMetric(); libogc only reads the first counter, so one metric at a
 * time, 6 frames each), from the start of the frame until the GPU is done:
 * the GPU's clock (a check of the 243 MHz conversion), vertices, how long
 * the transform and lighting units were busy, how long they waited for the
 * pixel stages behind them (fill rate) or for input (the CPU's commands and
 * vertex data from memory), and the pixel quads drawn (overdraw). Dolphin
 * reads 0 for all of them; the Wii doesn't.
 *
 * Results go to the console (reopened at the end) and the log.
 *
 * Memory: under 1 KB of results in .bss.
 */
#ifndef GUAR_SCENE_PERFPROBE_H
#define GUAR_SCENE_PERFPROBE_H

/* Registers the command. Call after video_init(). */
void perfprobe_init(void);

/* Main loop, every frame on the cell page, before anything draws (the GPU
 * is idle). */
void perfprobe_frame(void);

/* Main loop, every frame on other pages: stops a measurement, putting the
 * settings back. */
void perfprobe_stop(void);

#endif

/*
 * hitch.h - where the slowest frames' time went, to find what stutters
 * (cells coming in, flying fast). The main loop marks the end of each part
 * of a frame's work (hitch_mark); the slowest frames keep their parts'
 * times. The `hitches` console command lists the slowest since it was last
 * used, and the log gets the slowest of the whole run at exit.
 *
 * Plain C with no libogc dependency (the clock is passed in), so it's
 * tested on a PC.
 *
 * Memory: static, about 4 KB.
 */
#ifndef GUAR_CORE_HITCH_H
#define GUAR_CORE_HITCH_H

#include <stdbool.h>
#include <stdint.h>

#define HITCH_PARTS 24 /* parts of a frame told apart; more go into the last */
#define HITCH_KEPT  8  /* the slowest frames kept */

typedef struct HitchPart {
    const char *name; /* a string that lives as long as the program */
    uint32_t us;
} HitchPart;

typedef struct HitchFrame {
    uint32_t number;      /* frames since hitch_init() */
    float cpu_ms, gpu_ms; /* its work, then the wait for the GPU */
    float frame_ms;       /* its start to the next frame's */
    int part_count;
    HitchPart parts[HITCH_PARTS]; /* the slowest first; "other" is what no mark covered */
} HitchFrame;

/* now_us: a clock in microseconds. Adds the console command. */
void hitch_init(uint64_t (*now_us)(void));

/* The start of a frame, just after frametime_begin(): the frame that just
 * ended took cpu_ms of work, then gpu_ms waiting for the GPU (frametime.h);
 * budget_ms is how long its work may take (a refresh, or two at 30 fps).
 * Its length, start to start, is measured here. */
void hitch_begin(float cpu_ms, float gpu_ms, float budget_ms);

/* The frame begun last isn't counted: nobody sees it (a loading screen). */
void hitch_skip(void);

/* The time since the last mark (or the frame's start) was spent on part. */
void hitch_mark(const char *part);

/* The slowest frames (CPU and GPU together), the slowest first: at most
 * max into out; returns how many. Since the last look, which starts the
 * next look's list and counts afresh; or, whole_run, since hitch_init(). */
int hitch_take(HitchFrame *out, int max, bool whole_run);

/* The frames since the last look, and how many of them were busy for
 * longer than their budget. */
void hitch_counts(uint32_t *frames, uint32_t *over);

/* Logs the slowest frames of the whole run. */
void hitch_log(void);

#endif

/*
 * screenshot.h - pictures of the screen, for the maintainer to send back:
 * "shot" in the console (or F12 on a USB keyboard), and `perf` takes one of
 * the view it measures.
 *
 * Each is the frame's external framebuffer as it is (YUV 4:2:2, as the TV
 * gets it), with a 16-byte header ("GSHT", width, height, flags: 1 =
 * widescreen, the label's length, the byte count) and a label saying why
 * it was taken (formats.md). At the end of the frame it's copied into a
 * buffer, and a low-priority thread writes it into the first free 768 KB
 * slot of logs/shots.bin, which `make sdlog` makes on the PC (or, without
 * it, logs/shot-NNN.gsh), 32 KB at a time so the loaders get turns: the
 * maintainer's USB stick took up to 12 s for one, which froze the game
 * when it was written in the frame. `make sdlog` turns them into PNGs
 * (tools/converter/shots.py) and empties the slots. One at a time: a new
 * one waits until the last is written.
 *
 * Memory: a 768 KB buffer from MEM2 (mem2_take, at start-up) and the
 * writer's 16 KB stack in .bss.
 */
#ifndef GUAR_GFX_SCREENSHOT_H
#define GUAR_GFX_SCREENSHOT_H

#include <gccore.h>

/* Registers the "shot" command, takes the picture buffer (768 KB of MEM2)
 * and starts the writer thread. Call during start-up (mem2.h). */
void screenshot_init(void);

/* Waits for a picture being written, and stops the writer. */
void screenshot_shutdown(void);

/* Takes one at the end of the next frame drawn with the console closed;
 * why goes into the log beside its name (copied). */
void screenshot_request(const char *why);

/* The same at the end of the next frame, console and all (scripted runs'
 * pictures: what's on screen). */
void screenshot_request_as_is(const char *why);

/* Whether a picture is asked for or still being written. */
bool screenshot_busy(void);

/* video_end_frame(), once the GPU has copied the frame to xfb. */
void screenshot_frame_done(const void *xfb, u16 width, u16 height, bool widescreen);

#endif

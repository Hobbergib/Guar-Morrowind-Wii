/*
 * screenshot.h - pictures of the screen, for the maintainer to send back:
 * "shot" in the console (or F12 on a USB keyboard), and `perf` takes one of
 * the view it measures.
 *
 * Each is the frame's external framebuffer (YUV 4:2:2, as the TV gets
 * it), copied into a buffer at the end of the frame. A low-priority thread
 * turns it into a PNG (core/yuvrows.h, core/pngwrite.h): RGB, stretched to
 * 16:9 when the game is widescreen (853 x 480), with why it was taken as
 * its description. It writes it to guar/screenshots/shot-NNN.png on the
 * drive, the first number that's free, 16 KB at a time so the loaders get
 * turns. Anyone can open them straight off the card; `make sdlog` also
 * moves them to the PC. One at a time: a new one waits until the last is
 * written (the log says how long each took).
 *
 * Memory: from MEM2 at start-up (mem2_take), a 768 KB buffer for the
 * picture and the encoder's state (about 170 KB, core/pngwrite.h); two
 * rows (6 KB) and the writer's 16 KB stack in .bss.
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

/*
 * screenshot.h - pictures of the screen, for the maintainer to send back:
 * "shot" in the console (or F12 on a USB keyboard), and `perf` takes one of
 * the view it measures.
 *
 * Each is the frame's external framebuffer as it is (YUV 4:2:2, as the TV
 * gets it), written to logs/shot-NNN.gsh next to the log: a 16-byte header
 * ("GSHT", width, height, flags: 1 = widescreen, the byte count) and the
 * rows. `make sdlog` turns them into PNGs on the PC and removes them from
 * the card (tools/converter/shots.py). Writing one takes the frame it's in
 * plus about 0.1 s (600 KB on USB).
 *
 * Memory: none; it writes straight from the framebuffer.
 */
#ifndef GUAR_GFX_SCREENSHOT_H
#define GUAR_GFX_SCREENSHOT_H

#include <gccore.h>

/* Registers the "shot" command. */
void screenshot_init(void);

/* Takes one at the end of the next frame drawn with the console closed;
 * why goes into the log beside its name (copied). */
void screenshot_request(const char *why);

/* video_end_frame(), once the GPU has copied the frame to xfb. */
void screenshot_frame_done(const void *xfb, u16 width, u16 height, bool widescreen);

#endif

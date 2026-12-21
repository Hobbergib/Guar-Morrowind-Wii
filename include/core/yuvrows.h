/*
 * yuvrows.h - a screenshot's rows from the TV picture to RGB: the external
 * framebuffer's YUV 4:2:2 (each pair of pixels as Y0 Cb Y1 Cr, BT.601
 * video range) to 8-bit RGB, and a row stretched to another width (linear),
 * so a widescreen picture comes out 16:9. Plain C, no libogc (host-tested:
 * test_yuvrows.c).
 *
 * Memory: none; the caller gives the rows.
 */
#ifndef GUAR_CORE_YUVROWS_H
#define GUAR_CORE_YUVROWS_H

#include <stdint.h>

/* width pixels (even) of src into width * 3 bytes of dst. */
void yuvrows_to_rgb(const uint8_t *src, uint8_t *dst, uint32_t width);

/* An RGB row of width pixels to new_width (the same width copies it). */
void yuvrows_stretch(const uint8_t *src, uint32_t width, uint8_t *dst, uint32_t new_width);

/* The width that shows height lines at 4:3, or 16:9 (widescreen). */
uint32_t yuvrows_shown_width(uint32_t height, int widescreen);

#endif

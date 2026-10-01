/*
 * draw2d.h - immediate-mode 2D drawing for the UI.
 *
 * All UI coordinates live in a 640x480 virtual canvas, origin top-left.
 * In widescreen the canvas gains extra space on the left and right
 * (draw2d_left() goes negative, draw2d_right() goes past 640), so 4:3
 * layouts stay centered and undistorted and edge-anchored elements can
 * use the extra room.
 */
#ifndef GUAR_GFX_DRAW2D_H
#define GUAR_GFX_DRAW2D_H

#include <gccore.h>

#define UI_WIDTH  640.0f
#define UI_HEIGHT 480.0f

/* Title-safe margins (5% per side, i.e. the middle 90%). */
#define UI_SAFE_X 32.0f
#define UI_SAFE_Y 24.0f

void draw2d_begin(void);

f32 draw2d_left(void);
f32 draw2d_right(void);

void draw2d_rect(f32 x, f32 y, f32 w, f32 h, GXColor color);
void draw2d_rect_outline(f32 x, f32 y, f32 w, f32 h, f32 thickness, GXColor color);

/* Textured drawing: bind a texture, then draw rectangles showing part of it
 * (u0,v0)-(u1,v1), tinted by color (white = unchanged). The texture stays
 * bound until draw2d_rect() or another bind. */
void draw2d_bind_texture(GXTexObj *texture);
void draw2d_textured_rect(f32 x, f32 y, f32 w, f32 h, f32 u0, f32 v0, f32 u1, f32 v1,
                          GXColor color);

#endif

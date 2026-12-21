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

/* Draw calls (GX_Begin) issued during the previous frame, for the debug
 * overlay. Every rectangle and text glyph is one. */
u32 draw2d_draw_calls(void);

f32 draw2d_left(void);
f32 draw2d_right(void);

/* A framebuffer pixel in canvas units: 1 x 1 in 4:3; in 16:9 the 640
 * pixels span the wider canvas, so 4/3 across. draw2d_snap_x/y() move a
 * position to the nearest pixel edge, for text drawn pixel for pixel. */
f32 draw2d_pixel_width(void);
f32 draw2d_pixel_height(void);
f32 draw2d_snap_x(f32 x);
f32 draw2d_snap_y(f32 y);

void draw2d_rect(f32 x, f32 y, f32 w, f32 h, GXColor color);
void draw2d_rect_outline(f32 x, f32 y, f32 w, f32 h, f32 thickness, GXColor color);

/* Many rectangles in one draw call: draw2d_rects_begin(count), then exactly
 * count draw2d_rects_quad() calls, then draw2d_rects_end(). begin returns
 * false (draw nothing) when count is 0. */
bool draw2d_rects_begin(int count);
void draw2d_rects_quad(f32 x, f32 y, f32 w, f32 h, GXColor color);
void draw2d_rects_end(void);

/* Textured drawing: bind a texture, then draw rectangles showing part of it
 * (u0,v0)-(u1,v1), tinted by color (white = unchanged). The texture stays
 * bound until draw2d_rect() or another bind. */
void draw2d_bind_texture(GXTexObj *texture);
void draw2d_textured_rect(f32 x, f32 y, f32 w, f32 h, f32 u0, f32 v0, f32 u1, f32 v1,
                          GXColor color);

/* Many textured quads in one draw call, which is much cheaper than one
 * draw2d_textured_rect() each: draw2d_textured_begin(count), then exactly
 * count draw2d_textured_quad() calls, then draw2d_textured_end(). begin
 * returns false (draw nothing) when no texture is bound or count is 0. */
bool draw2d_textured_begin(int count);
void draw2d_textured_quad(f32 x, f32 y, f32 w, f32 h, f32 u0, f32 v0, f32 u1, f32 v1, GXColor c);
void draw2d_textured_end(void);

/* The same in a compact vertex format, for text: positions in eighths of a
 * canvas unit (DRAW2D_EIGHTHS, from -4096 to 4095 units) and texture
 * coordinates in 128ths (0-128, so a texture at most 128 texels on
 * a side maps exactly when it's 128 wide). Bind with draw2d_bind_compact(). */
#define DRAW2D_EIGHTHS 8
void draw2d_bind_compact(GXTexObj *texture);
bool draw2d_compact_begin(int count);
void draw2d_compact_quad(s16 x, s16 y, s16 w, s16 h, u8 u0, u8 v0, u8 u1, u8 v1, GXColor c);

#endif

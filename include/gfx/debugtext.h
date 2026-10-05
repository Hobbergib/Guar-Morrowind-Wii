/*
 * debugtext.h - simple text for debug overlays and test screens.
 *
 * Uses a built-in 8x8 pixel font (see debugfont.c) covering printable ASCII,
 * and for the console Go Mono Bold, anti-aliased (consolefont.c).
 * This is for developers, not for the game's own UI, which will use proper
 * fonts rendered by the converter.
 */
#ifndef GUAR_GFX_DEBUGTEXT_H
#define GUAR_GFX_DEBUGTEXT_H

#include <gccore.h>

#define DEBUGFONT_FIRST  0x20 /* ' ' */
#define DEBUGFONT_GLYPHS 95   /* ' ' through '~' */

extern const u8 k_debugfont[DEBUGFONT_GLYPHS][8];
extern const u8 k_consolefont[128 * 128]; /* consolefont.c: the IA4 texture */

/* Builds the font texture. Call once at startup, after video_init(). */
void debugtext_init(void);

/*
 * Draws text with its top-left corner at (x, y) in UI canvas coordinates.
 * Each character is 8 * scale pixels square; '\n' starts a new line.
 * Characters outside printable ASCII are drawn as '?'. The text gets a dark
 * shadow so it stays readable on any background (part of the font texture,
 * so text is one draw call of 40 bytes a character: compact vertices).
 * Positions round to whole pixels.
 * Call between draw2d_begin() and video_end_frame().
 */
void debugtext_draw(f32 x, f32 y, int scale, GXColor color, const char *text);

/* The console's text: Go Mono Bold, anti-aliased, 8 pixels a character across
 * and 13 a line (DEBUGTEXT_CONSOLE_LINE). Same shadow, same cost. */
#define DEBUGTEXT_CONSOLE_LINE 13
void debugtext_draw_console(f32 x, f32 y, GXColor color, const char *text);
void debugtext_printf_console(f32 x, f32 y, GXColor color, const char *format, ...)
    __attribute__((format(printf, 4, 5)));

/* Like debugtext_draw(), with printf-style formatting (up to 255 characters). */
void debugtext_printf(f32 x, f32 y, int scale, GXColor color, const char *format, ...)
    __attribute__((format(printf, 5, 6)));

#endif

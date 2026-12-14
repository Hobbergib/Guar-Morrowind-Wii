/*
 * uitext.h - the menus' text and colours.
 *
 * Text is the game's font (gfx/font.h), or the debug font at twice its size
 * when the pack has none. The colours are OpenMW's defaults for
 * Morrowind.ini's [FontColor] values (normal, over, pressed, header,
 * disabled); the pack doesn't carry the player's own yet.
 */
#ifndef GUAR_UI_UITEXT_H
#define GUAR_UI_UITEXT_H

#include <gccore.h>

extern const GXColor k_ui_normal;   /* FontColor color_normal */
extern const GXColor k_ui_over;     /* color_normal_over: focused */
extern const GXColor k_ui_pressed;  /* color_normal_pressed */
extern const GXColor k_ui_header;   /* color_header */
extern const GXColor k_ui_disabled; /* color_disabled */
extern const GXColor k_ui_panel;    /* a menu's background */
extern const GXColor k_ui_border;   /* its frame */
extern const GXColor k_ui_focus;    /* behind the focused item */

f32 uitext_line_height(void);
f32 uitext_width(const char *text);

/* How big text is when drawn at max_width (as uitext_draw). */
void uitext_size(const char *text, f32 max_width, f32 *width, f32 *height);

/* Draws text from its top-left corner; with max_width >= 0 the game's font
 * wraps it at spaces. Returns the height drawn. */
f32 uitext_draw(f32 x, f32 y, f32 max_width, GXColor color, const char *text);
void uitext_draw_centered(f32 x, f32 y, GXColor color, const char *text);
void uitext_draw_right(f32 right, f32 y, GXColor color, const char *text);

/* One line scale times the menus' text size, centered in the box (x, y,
 * w, h); the debug font draws it at its own size. For labels on icons. */
void uitext_draw_in(f32 x, f32 y, f32 w, f32 h, f32 scale, GXColor color, const char *text);

/* How wide uitext_draw_in draws text at scale. */
f32 uitext_width_scaled(const char *text, f32 scale);

/* A panel: a window, as ui/uiskin.h draws it. */
void uitext_panel(f32 x, f32 y, f32 w, f32 h);

#endif

/*
 * font.h - the game's own font, for the game's text.
 *
 * The converter takes the font Morrowind.ini names (Fonts_Font_0, the
 * game's magic_cards_regular) from the player's data, as OpenMW does, and
 * puts it in the pack as fonts/default.gfn (tools/converter/font.py). Text
 * is laid out as MyGUI lays it out for OpenMW (gfx/fontlayout.h). Without
 * that file (an install with no fonts) font_ready() is false and callers
 * use the debug font (gfx/debugtext.h), where OpenMW would use its own free
 * font, MysticCards.
 *
 * Memory: the font file (about 8 KB of glyphs plus its atlas, one byte a
 * texel) is read once at start-up into one block from the heap, kept for
 * the whole run, like the frame arena; nothing is allocated after that.
 *
 * Text is Windows-1252, the game's own encoding: one glyph per byte.
 */
#ifndef GUAR_GFX_FONT_H
#define GUAR_GFX_FONT_H

#include <gccore.h>

#include "gfx/fontlayout.h"

/* Loads the font. Call after gamedata_init() and video_init(). */
void font_init(void);

bool font_ready(void);
const FontData *font_data(void);

/* The height of a line, pixels (0 without the font). */
f32 font_line_height(void);

/* How wide text is on one line (to its first '\n'), pixels. */
f32 font_text_width(const char *text);

/* How big text is when drawn with max_width (as font_draw): the widest
 * line's width, and the height of its lines. */
void font_text_size(const char *text, f32 max_width, f32 *width, f32 *height);

/*
 * Draws text with its first line's top-left corner at (x, y) on the UI
 * canvas, tinted by color; '\n' starts a new line. With max_width >= 0,
 * lines wrap at spaces to fit it. One draw call. Returns the height drawn.
 * Call between draw2d_begin() and video_end_frame().
 */
f32 font_draw(f32 x, f32 y, f32 max_width, GXColor color, const char *text);

/* Draws one line of text centered on x. */
void font_draw_centered(f32 x, f32 y, GXColor color, const char *text);

#endif

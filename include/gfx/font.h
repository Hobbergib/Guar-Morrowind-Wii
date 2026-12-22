/*
 * font.h - the game's own font, and the menus' font, for the game's text.
 *
 * The game's font: the converter takes the font Morrowind.ini names
 * (Fonts_Font_0, the game's magic_cards_regular) from the player's data, as
 * OpenMW does, and puts it in the pack as fonts/default.gfn
 * (tools/converter/font.py). It's drawn when the menus' font can't be
 * read. Without either, callers use the debug font (gfx/debugtext.h).
 *
 * The menus' font (a Wii-specific choice, setting ui.font): one of the
 * fonts/menu/NAME.gfn files the converter puts in the pack, three of the game's and
 * three free ones, each with its line cut to its letters so that one
 * layout suits them all. Some of the game's fonts have strokes too thin to
 * read on a TV, so the player picks; without the chosen file the menus use
 * the game's font. All the text of the game's interface is in it: menus,
 * window titles, message boxes, the loading screen, and what's over the
 * world (the prompt over a door, messages such as "Locked"). Only the
 * debug overlay and the console have their own (gfx/debugtext.h).
 *
 * Text is laid out as MyGUI lays it out for OpenMW (gfx/fontlayout.h).
 *
 * Memory: two blocks from the heap, taken at start-up and kept for the
 * whole run, like the frame arena: the game's font (about 30 KB: 8 KB of
 * glyphs plus its atlas, a byte a texel), and one as big as the biggest
 * menu font in the pack (about 66 KB), which a newly chosen menu font is
 * read into. Nothing is allocated after start-up.
 *
 * Text is Windows-1252, the game's own encoding: one glyph per byte.
 */
#ifndef GUAR_GFX_FONT_H
#define GUAR_GFX_FONT_H

#include <gccore.h>

#include "gfx/fontlayout.h"

typedef struct Font Font;

/* Loads the game's font and registers ui.font. Call after gamedata_init()
 * and video_init(). */
void font_init(void);

/* Loads the menus' font when ui.font has changed: once a frame, before
 * anything is drawn (it reads the card the first time, and after a
 * change). */
void font_update(void);

/* The game's font, or NULL without one. */
const Font *font_game(void);

/* The menus' font, else the game's, else NULL. */
const Font *font_menu(void);

/* Which font the menus have: ui.font's name for it ("fira"), "game" when
 * they fall back to the game's font, or "none". For the autotest. */
const char *font_menu_name(void);

const FontData *font_data(const Font *font);

/* The height of a line, pixels. */
f32 font_line_height(const Font *font);

/* How wide text is on one line (to its first '\n'), pixels. */
f32 font_text_width(const Font *font, const char *text);

/* How big text is when drawn with max_width (as font_draw): the widest
 * line's width, and the height of its lines. */
void font_text_size(const Font *font, const char *text, f32 max_width, f32 *width, f32 *height);

/*
 * Draws text with its first line's top-left corner at (x, y) on the UI
 * canvas, tinted by color; '\n' starts a new line. With max_width >= 0,
 * lines wrap at spaces to fit it. One draw call. Returns the height drawn.
 * Call between draw2d_begin() and video_end_frame().
 */
f32 font_draw(const Font *font, f32 x, f32 y, f32 max_width, GXColor color, const char *text);

/* Draws text scale times its size (no wrapping), as font_draw. For small
 * labels, such as a button icon's letter; the atlas is filtered, so
 * scales from about 0.5 to 1 stay clean. */
f32 font_draw_scaled(const Font *font, f32 x, f32 y, f32 scale, GXColor color, const char *text);

/* Draws one line of text centered on x. */
void font_draw_centered(const Font *font, f32 x, f32 y, GXColor color, const char *text);

#endif

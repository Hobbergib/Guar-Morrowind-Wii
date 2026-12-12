/*
 * fontlayout.h - the game font's glyph table and how text is laid out with
 * it, as MyGUI does for OpenMW (TextView): no drawing, so it's tested on a
 * PC (tests/host/test_fontlayout.c). gfx/font.c draws with it.
 *
 * The font is a .gfn from the pack (docs/formats.md, tools/converter/font.py):
 * the game's bitmap font, 256 glyphs, one per byte of the game's Windows-1252
 * text. A glyph is drawn at the pen plus its bearing, at its size, and the
 * pen moves on by bearing x plus advance. A line is the font's size tall.
 *
 * Not yet: MyGUI's colour tags ("#RRGGBB", "##"), which OpenMW's own
 * interface text uses; they come with the interface that needs them.
 */
#ifndef GUAR_GFX_FONTLAYOUT_H
#define GUAR_GFX_FONTLAYOUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FONTLAYOUT_HEADER  32
#define FONTLAYOUT_GLYPHS  256
#define FONTLAYOUT_VERSION 1

typedef struct FontGlyph {
    uint16_t x, y, w, h; /* in the atlas, texels; 0 x 0 = nothing to draw */
    float width, height; /* drawn size, pixels */
    float advance;
    float bearing_x, bearing_y; /* from the pen, at the line's top */
} FontGlyph;

typedef struct FontData {
    float size; /* the line height */
    uint16_t atlas_width, atlas_height;
    uint8_t format;                    /* GX texture format: GX_TF_IA4 */
    uint8_t cursor;                    /* the glyph for a text cursor */
    uint32_t texel_offset, texel_size; /* in the file */
    FontGlyph glyphs[FONTLAYOUT_GLYPHS];
} FontData;

/* Reads a .gfn's header and glyph table. False if it isn't one this
 * version understands, or its texels lie outside the file. */
bool fontlayout_parse(const uint8_t *file, size_t size, FontData *out);

/* How far the pen moves over a glyph: bearing x plus advance. */
float fontlayout_full_advance(const FontData *font, unsigned char c);

/* The width of len bytes of text on one line ('\n' isn't special here),
 * rounded up to whole pixels as MyGUI does. */
float fontlayout_width(const FontData *font, const char *text, size_t len);

/*
 * The first line of text: returns how many bytes it shows and sets *next
 * to where the next line starts (strlen(text) at the end). A line ends at
 * '\n' (or "\r\n", '\r'), or, when max_width >= 0, before the glyph that
 * would take it past max_width, going back to the line's last space or
 * tab, which is dropped (MyGUI's roll-back). A word longer than a line
 * isn't split.
 */
size_t fontlayout_line(const FontData *font, const char *text, float max_width, size_t *next);

/* How many lines text takes at max_width (1 for ""). */
int fontlayout_count_lines(const FontData *font, const char *text, float max_width);

#endif

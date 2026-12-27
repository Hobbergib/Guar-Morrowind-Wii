/*
 * uitext.h - the menus' text and colours.
 *
 * Text is in the menus' font (ui.font, gfx/font.h), or the debug font as the
 * overlay draws it (debugtext_draw_crisp) when the pack has none.
 */
#ifndef GUAR_UI_UITEXT_H
#define GUAR_UI_UITEXT_H

#include <gccore.h>

/* The menus' colours: Morrowind.ini's [FontColor] values from the pack
 * (pack/fontcolors.txt), OpenMW's defaults without one. */
typedef enum {
    UI_NORMAL,   /* FontColor color_normal */
    UI_OVER,     /* color_normal_over: focused */
    UI_PRESSED,  /* color_normal_pressed */
    UI_HEADER,   /* color_header */
    UI_DISABLED, /* color_disabled */
    UI_BORDER,   /* its frame: color_normal */
    UI_FOCUS,    /* behind the focused item: color_normal, faint */
    UI_LINK,     /* a talk's: color_link, a topic one can ask about */
    UI_LINK_OVER,
    UI_ANSWER, /* color_answer: a choice */
    UI_ANSWER_OVER,
    UI_NOTIFY,       /* color_notify: a message in it */
    UI_LIKING,       /* color_magic: how much someone likes the player */
    UI_JOURNAL_LINK, /* color_journal_link: a topic named in the journal */
    UI_JOURNAL_LINK_OVER,
    UI_JOURNAL_TOPIC, /* color_journal_topic: in its lists */
    UI_JOURNAL_TOPIC_OVER,
    UI_COLOR_COUNT
} UiColor;

GXColor uitext_color(UiColor which);

/* Reads the pack's colours (font_init's time: start-up). */
void uitext_load_colors(void);

f32 uitext_line_height(void);
f32 uitext_width(const char *text);

/* The first line of text wrapped at max_width: how many bytes it shows, and
 * where the next begins (as font layout does: gfx/fontlayout.h). Then a
 * piece of a line, drawn from its top left corner, and its width: both
 * return the width. For text in more than one colour. */
size_t uitext_line(const char *text, f32 max_width, size_t *next);
f32 uitext_draw_part(f32 x, f32 y, GXColor color, const char *text, size_t length);
f32 uitext_part_width(const char *text, size_t length);

/* How big text is when drawn at max_width (as uitext_draw). */
void uitext_size(const char *text, f32 max_width, f32 *width, f32 *height);

/* Draws text from its top-left corner; with max_width >= 0 the font
 * wraps it at spaces. Returns the height drawn. */
f32 uitext_draw(f32 x, f32 y, f32 max_width, GXColor color, const char *text);
/* The same for a formatted line (at most 255 characters). */
f32 uitext_printf(f32 x, f32 y, f32 max_width, GXColor color, const char *format, ...)
    __attribute__((format(printf, 5, 6)));

void uitext_draw_centered(f32 x, f32 y, GXColor color, const char *text);
void uitext_draw_right(f32 right, f32 y, GXColor color, const char *text);

/* One line scale times the menus' text size, centered in the box (x, y,
 * w, h); the debug font draws it 8 x 8. For labels on icons. */
void uitext_draw_in(f32 x, f32 y, f32 w, f32 h, f32 scale, GXColor color, const char *text);

/* How wide uitext_draw_in draws text at scale. */
f32 uitext_width_scaled(const char *text, f32 scale);

/* A panel: a window, as ui/uiskin.h draws it. */
void uitext_panel(f32 x, f32 y, f32 w, f32 h);

#endif

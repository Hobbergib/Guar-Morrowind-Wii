#include <string.h>

#include "gfx/debugtext.h"
#include "gfx/draw2d.h"
#include "gfx/font.h"
#include "ui/uiskin.h"
#include "ui/uitext.h"

const GXColor k_ui_normal = { 202, 165, 96, 255 };
const GXColor k_ui_over = { 223, 201, 159, 255 };
const GXColor k_ui_pressed = { 243, 237, 221, 255 };
const GXColor k_ui_header = { 223, 201, 159, 255 };
const GXColor k_ui_disabled = { 179, 168, 135, 255 };
const GXColor k_ui_panel = { 0, 0, 0, 200 };
const GXColor k_ui_border = { 202, 165, 96, 255 };
const GXColor k_ui_focus = { 202, 165, 96, 48 };

#define DEBUG_SCALE 2    /* the debug font's 8 x 8, twice the size */
#define WRAP_MAX    2048 /* the longest text the debug font wraps (a script's message) */

/* The debug font's text wrapped at max_width (when >= 0): a space that
 * would take a line past it becomes a line break, as the game's font
 * wraps (a word longer than a line isn't split). Text past WRAP_MAX is
 * left as it is. */
static const char *debug_wrap(const char *text, f32 max_width)
{
    static char s_wrapped[WRAP_MAX];
    size_t len = strlen(text);
    int per_line = (int)(max_width / (8.0f * DEBUG_SCALE));
    if (max_width < 0.0f || len >= sizeof s_wrapped || per_line < 1)
        return text;
    memcpy(s_wrapped, text, len + 1);
    int line_start = 0, last_space = -1;
    for (int i = 0; i < (int)len; i++) {
        if (s_wrapped[i] == '\n') {
            line_start = i + 1;
            last_space = -1;
            continue;
        }
        if (s_wrapped[i] == ' ')
            last_space = i;
        if (i - line_start >= per_line && last_space > line_start) {
            s_wrapped[last_space] = '\n';
            line_start = last_space + 1;
            last_space = -1;
        }
    }
    return s_wrapped;
}

f32 uitext_line_height(void)
{
    const Font *f = font_menu();
    return f ? font_line_height(f) : 8.0f * DEBUG_SCALE;
}

f32 uitext_width(const char *text)
{
    const Font *f = font_menu();
    if (f)
        return font_text_width(f, text);
    const char *end = strchr(text, '\n');
    size_t len = end ? (size_t)(end - text) : strlen(text);
    return (f32)len * 8.0f * DEBUG_SCALE;
}

void uitext_size(const char *text, f32 max_width, f32 *width, f32 *height)
{
    const Font *f = font_menu();
    if (f) {
        font_text_size(f, text, max_width, width, height);
        return;
    }
    text = debug_wrap(text, max_width);
    int lines = 1, longest = 0, run = 0;
    for (const char *p = text; *p; p++) {
        if (*p == '\n') {
            lines++;
            run = 0;
        } else if (++run > longest) {
            longest = run;
        }
    }
    *width = (f32)longest * 8.0f * DEBUG_SCALE;
    *height = (f32)lines * 8.0f * DEBUG_SCALE;
}

f32 uitext_draw(f32 x, f32 y, f32 max_width, GXColor color, const char *text)
{
    const Font *f = font_menu();
    if (f)
        return font_draw(f, x, y, max_width, color, text);
    text = debug_wrap(text, max_width);
    debugtext_draw(x, y, DEBUG_SCALE, color, text);
    int lines = 1;
    for (const char *p = text; *p; p++)
        lines += *p == '\n';
    return (f32)lines * 8.0f * DEBUG_SCALE;
}

void uitext_draw_centered(f32 x, f32 y, GXColor color, const char *text)
{
    uitext_draw(x - uitext_width(text) * 0.5f, y, -1.0f, color, text);
}

void uitext_draw_right(f32 right, f32 y, GXColor color, const char *text)
{
    uitext_draw(right - uitext_width(text), y, -1.0f, color, text);
}

f32 uitext_width_scaled(const char *text, f32 scale)
{
    return font_menu() ? uitext_width(text) * scale : uitext_width(text) * 0.5f;
}

void uitext_draw_in(f32 x, f32 y, f32 w, f32 h, f32 scale, GXColor color, const char *text)
{
    const Font *f = font_menu();
    if (!f) {
        f32 tw = uitext_width(text) * 0.5f; /* the debug font at its own size */
        debugtext_draw(x + (w - tw) * 0.5f, y + (h - 8.0f) * 0.5f, 1, color, text);
        return;
    }
    f32 tw = font_text_width(f, text) * scale, th = font_line_height(f) * scale;
    font_draw_scaled(f, x + (w - tw) * 0.5f, y + (h - th) * 0.5f, scale, color, text);
}

void uitext_panel(f32 x, f32 y, f32 w, f32 h)
{
    uiskin_window(x, y, w, h);
}

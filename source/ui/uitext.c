#include <string.h>

#include "gfx/debugtext.h"
#include "gfx/draw2d.h"
#include "gfx/font.h"
#include "ui/uitext.h"

const GXColor k_ui_normal = { 202, 165, 96, 255 };
const GXColor k_ui_over = { 223, 201, 159, 255 };
const GXColor k_ui_pressed = { 243, 237, 221, 255 };
const GXColor k_ui_header = { 223, 201, 159, 255 };
const GXColor k_ui_disabled = { 179, 168, 135, 255 };
const GXColor k_ui_panel = { 0, 0, 0, 200 };
const GXColor k_ui_border = { 202, 165, 96, 255 };
const GXColor k_ui_focus = { 202, 165, 96, 48 };

#define DEBUG_SCALE 2 /* the debug font's 8 x 8, twice the size */

f32 uitext_line_height(void)
{
    return font_ready() ? font_line_height() : 8.0f * DEBUG_SCALE;
}

f32 uitext_width(const char *text)
{
    if (font_ready())
        return font_text_width(text);
    const char *end = strchr(text, '\n');
    size_t len = end ? (size_t)(end - text) : strlen(text);
    return (f32)len * 8.0f * DEBUG_SCALE;
}

void uitext_size(const char *text, f32 max_width, f32 *width, f32 *height)
{
    if (font_ready()) {
        font_text_size(text, max_width, width, height);
        return;
    }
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
    if (font_ready())
        return font_draw(x, y, max_width, color, text);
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

void uitext_panel(f32 x, f32 y, f32 w, f32 h)
{
    draw2d_rect(x, y, w, h, k_ui_panel);
    draw2d_rect_outline(x, y, w, h, 2.0f, k_ui_border);
}

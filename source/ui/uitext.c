#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/gamedata.h"
#include "gfx/debugtext.h"
#include "gfx/draw2d.h"
#include "gfx/font.h"
#include "ui/uiskin.h"
#include "ui/uitext.h"

#define FONT_COLORS "pack/fontcolors.txt"

/* OpenMW's defaults (files/openmw.cfg's fallback values) until the pack's
 * are read. Static: 52 bytes. */
static GXColor s_colors[UI_COLOR_COUNT] = {
    [UI_NORMAL] = { 202, 165, 96, 255 },
    [UI_OVER] = { 223, 201, 159, 255 },
    [UI_PRESSED] = { 243, 237, 221, 255 },
    [UI_HEADER] = { 223, 201, 159, 255 },
    [UI_DISABLED] = { 179, 168, 135, 255 },
    [UI_BORDER] = { 202, 165, 96, 255 },
    [UI_FOCUS] = { 202, 165, 96, 48 },
    [UI_LINK] = { 112, 126, 207, 255 },
    [UI_LINK_OVER] = { 143, 155, 218, 255 },
    [UI_ANSWER] = { 150, 50, 30, 255 },
    [UI_ANSWER_OVER] = { 223, 201, 159, 255 },
    [UI_NOTIFY] = { 223, 201, 159, 255 },
    [UI_LIKING] = { 53, 69, 159, 255 },
    [UI_JOURNAL_LINK] = { 37, 49, 112, 255 },
    [UI_JOURNAL_LINK_OVER] = { 58, 77, 175, 255 },
    [UI_JOURNAL_TOPIC] = { 0, 0, 0, 255 },
    [UI_JOURNAL_TOPIC_OVER] = { 58, 77, 175, 255 },
};

/* pack/fontcolors.txt's names (the converter's, color_ dropped). */
static const struct {
    const char *name;
    UiColor color;
} k_color_names[] = {
    { "normal", UI_NORMAL },
    { "normal_over", UI_OVER },
    { "normal_pressed", UI_PRESSED },
    { "header", UI_HEADER },
    { "disabled", UI_DISABLED },
    { "link", UI_LINK },
    { "link_over", UI_LINK_OVER },
    { "answer", UI_ANSWER },
    { "answer_over", UI_ANSWER_OVER },
    { "notify", UI_NOTIFY },
    { "magic", UI_LIKING },
    { "journal_link", UI_JOURNAL_LINK },
    { "journal_link_over", UI_JOURNAL_LINK_OVER },
    { "journal_topic", UI_JOURNAL_TOPIC },
    { "journal_topic_over", UI_JOURNAL_TOPIC_OVER },
};

GXColor uitext_color(UiColor which)
{
    return s_colors[which];
}

void uitext_load_colors(void)
{
    char *text = gamedata_load_text(FONT_COLORS, NULL);
    if (!text)
        return; /* an older pack: the defaults */
    for (char *line = strtok(text, "\n"); line; line = strtok(NULL, "\n")) {
        char name[32];
        unsigned r, g, b;
        if (sscanf(line, "%31s %u %u %u", name, &r, &g, &b) != 4)
            continue;
        for (size_t i = 0; i < sizeof k_color_names / sizeof k_color_names[0]; i++)
            if (strcmp(name, k_color_names[i].name) == 0)
                s_colors[k_color_names[i].color] = (GXColor){ (u8)r, (u8)g, (u8)b, 255 };
    }
    free(text);
    /* The frame and the focus follow the text, as OpenMW's frame
     * textures sit beside text in color_normal. */
    GXColor normal = s_colors[UI_NORMAL];
    s_colors[UI_BORDER] = normal;
    s_colors[UI_FOCUS] = (GXColor){ normal.r, normal.g, normal.b, 48 };
}

#define DEBUG_LABEL 8.0f /* a character of a label in the debug font */
#define WRAP_MAX    2048 /* the longest text the debug font wraps (a script's message) */

/* The debug font's text wrapped at max_width (when >= 0): a space that
 * would take a line past it becomes a line break, as the game's font
 * wraps (a word longer than a line isn't split). Text past WRAP_MAX is
 * left as it is. */
static const char *debug_wrap(const char *text, f32 max_width)
{
    static char s_wrapped[WRAP_MAX];
    size_t len = strlen(text);
    int per_line = (int)(max_width / debugtext_crisp_advance());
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
    return f ? font_line_height(f) : debugtext_crisp_height();
}

size_t uitext_line(const char *text, f32 max_width, size_t *next)
{
    const Font *f = font_menu();
    if (f)
        return fontlayout_line(font_data(f), text, max_width, next);
    /* The debug font: as many characters as fit, back to the last space. */
    size_t most = (size_t)(max_width / debugtext_crisp_advance()), at = 0, space = 0;
    most = most > 0 ? most : 1;
    while (text[at] && text[at] != '\n' && (at < most || !space)) {
        if (text[at] == ' ')
            space = at;
        at++;
    }
    if (text[at] && text[at] != '\n' && text[at] != ' ')
        at = space;
    *next = at + (text[at] != '\0');
    return at;
}

f32 uitext_part_width(const char *text, size_t length)
{
    const Font *f = font_menu();
    return f ? fontlayout_width(font_data(f), text, length)
             : (f32)length * debugtext_crisp_advance();
}

f32 uitext_draw_part(f32 x, f32 y, GXColor color, const char *text, size_t length)
{
    char part[256];
    snprintf(part, sizeof part, "%.*s", (int)length, text);
    uitext_draw(x, y, -1.0f, color, part);
    return uitext_part_width(text, length);
}

f32 uitext_width(const char *text)
{
    const Font *f = font_menu();
    if (f)
        return font_text_width(f, text);
    const char *end = strchr(text, '\n');
    size_t len = end ? (size_t)(end - text) : strlen(text);
    return (f32)len * debugtext_crisp_advance();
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
    *width = (f32)longest * debugtext_crisp_advance();
    *height = (f32)lines * debugtext_crisp_height();
}

f32 uitext_draw(f32 x, f32 y, f32 max_width, GXColor color, const char *text)
{
    const Font *f = font_menu();
    if (f)
        return font_draw(f, x, y, max_width, color, text);
    text = debug_wrap(text, max_width);
    debugtext_draw_crisp(x, y, color, text);
    int lines = 1;
    for (const char *p = text; *p; p++)
        lines += *p == '\n';
    return (f32)lines * debugtext_crisp_height();
}

f32 uitext_printf(f32 x, f32 y, f32 max_width, GXColor color, const char *format, ...)
{
    char text[256];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    return uitext_draw(x, y, max_width, color, text);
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
    return font_menu() ? uitext_width(text) * scale : (f32)strlen(text) * DEBUG_LABEL;
}

void uitext_draw_in(f32 x, f32 y, f32 w, f32 h, f32 scale, GXColor color, const char *text)
{
    const Font *f = font_menu();
    if (!f) {
        debugtext_draw(x + (w - uitext_width_scaled(text, scale)) * 0.5f,
                       y + (h - DEBUG_LABEL) * 0.5f, 1, color, text);
        return;
    }
    f32 tw = font_text_width(f, text) * scale, th = font_line_height(f) * scale;
    font_draw_scaled(f, x + (w - tw) * 0.5f, y + (h - th) * 0.5f, scale, color, text);
}

void uitext_panel(f32 x, f32 y, f32 w, f32 h)
{
    uiskin_window(x, y, w, h);
}

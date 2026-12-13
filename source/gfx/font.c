#include <malloc.h>
#include <math.h>
#include <string.h>

#include "core/arena.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "gfx/draw2d.h"
#include "gfx/font.h"

#define FONT_NAME "fonts/default.gfn"

static FontData s_font;
static GXTexObj s_texture;
static bool s_ready;
static f32 s_inv_width, s_inv_height; /* 1 / the atlas's size, for texture coordinates */

void font_init(void)
{
    u32 size = gamedata_size(FONT_NAME);
    if (size == 0) {
        log_info("font", "no %s in the data: the game's text uses the debug font", FONT_NAME);
        return;
    }
    /* Kept for the whole run: one block, never freed. */
    void *block = memalign(32, size);
    Arena arena;
    arena_init(&arena, "font", block, size);
    const u8 *file = gamedata_load(FONT_NAME, &arena, NULL);
    if (!file || !fontlayout_parse(file, size, &s_font) || s_font.format != GX_TF_IA4 ||
        s_font.texel_size < (u32)s_font.atlas_width * s_font.atlas_height) {
        log_warn("font", "%s couldn't be read; the game's text uses the debug font", FONT_NAME);
        free(block);
        return;
    }
    GX_InitTexObj(&s_texture, (void *)(file + s_font.texel_offset), s_font.atlas_width,
                  s_font.atlas_height, GX_TF_IA4, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_InitTexObjFilterMode(&s_texture, GX_LINEAR, GX_LINEAR);
    s_inv_width = 1.0f / (f32)s_font.atlas_width;
    s_inv_height = 1.0f / (f32)s_font.atlas_height;
    s_ready = true;
    log_info("font", "%s: size %.0f, a %u x %u atlas, %u bytes", FONT_NAME, (double)s_font.size,
             s_font.atlas_width, s_font.atlas_height, (unsigned)size);
}

bool font_ready(void)
{
    return s_ready;
}

const FontData *font_data(void)
{
    return s_ready ? &s_font : NULL;
}

f32 font_line_height(void)
{
    return s_ready ? s_font.size : 0.0f;
}

f32 font_text_width(const char *text)
{
    if (!s_ready)
        return 0.0f;
    const char *end = strchr(text, '\n');
    return fontlayout_width(&s_font, text, end ? (size_t)(end - text) : strlen(text));
}

static bool visible(unsigned char c)
{
    const FontGlyph *g = &s_font.glyphs[c];
    return g->w > 0 && g->h > 0 && g->width > 0.0f && g->height > 0.0f;
}

/* Lays text out from (x, y); with draw, emits its quads too. Returns how
 * many glyphs it shows; *height is the height of its lines. */
static int lay_out(f32 x, f32 y, f32 max_width, GXColor color, const char *text, bool draw,
                   f32 *height)
{
    int count = 0;
    f32 top = y;
    size_t at = 0;
    for (;;) {
        size_t next;
        size_t len = fontlayout_line(&s_font, text + at, max_width, &next);
        f32 pen = x;
        for (size_t i = 0; i < len; i++) {
            unsigned char c = (unsigned char)text[at + i];
            const FontGlyph *g = &s_font.glyphs[c];
            if (visible(c)) {
                if (draw)
                    draw2d_textured_quad(pen + g->bearing_x, top + g->bearing_y, g->width,
                                         g->height, g->x * s_inv_width, g->y * s_inv_height,
                                         (g->x + g->w) * s_inv_width, (g->y + g->h) * s_inv_height,
                                         color);
                count++;
            }
            pen += g->bearing_x + g->advance;
        }
        top += s_font.size;
        if (text[at + next] == '\0')
            break;
        at += next;
    }
    *height = top - y;
    return count;
}

void font_text_size(const char *text, f32 max_width, f32 *width, f32 *height)
{
    *width = 0.0f;
    *height = 0.0f;
    if (!s_ready)
        return;
    size_t at = 0;
    for (;;) {
        size_t next;
        size_t len = fontlayout_line(&s_font, text + at, max_width, &next);
        *width = fmaxf(*width, fontlayout_width(&s_font, text + at, len));
        *height += s_font.size;
        if (text[at + next] == '\0')
            break;
        at += next;
    }
}

f32 font_draw(f32 x, f32 y, f32 max_width, GXColor color, const char *text)
{
    if (!s_ready)
        return 0.0f;
    x = floorf(x + 0.5f);
    y = floorf(y + 0.5f);
    f32 height;
    /* One draw call needs the number of quads up front. */
    int count = lay_out(x, y, max_width, color, text, false, &height);
    if (count == 0)
        return height;
    draw2d_bind_texture(&s_texture);
    if (!draw2d_textured_begin(count))
        return height;
    lay_out(x, y, max_width, color, text, true, &height);
    draw2d_textured_end();
    return height;
}

void font_draw_centered(f32 x, f32 y, GXColor color, const char *text)
{
    font_draw(x - font_text_width(text) * 0.5f, y, -1.0f, color, text);
}

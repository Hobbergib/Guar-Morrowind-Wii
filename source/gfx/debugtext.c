#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "gfx/debugtext.h"
#include "gfx/draw2d.h"

/*
 * The font texture uses the I4 format (4-bit intensity). GX stores I4
 * textures as 8x8-texel blocks of 32 bytes, so each glyph is exactly one
 * block. The atlas is 16 glyphs wide and 6 tall.
 */
#define ATLAS_COLUMNS 16
#define ATLAS_ROWS    6
#define ATLAS_WIDTH   (ATLAS_COLUMNS * 8)
#define ATLAS_HEIGHT  (ATLAS_ROWS * 8)
#define BLOCK_BYTES   32

static GXTexObj s_texture;
static const GXColor k_shadow = { 0x00, 0x00, 0x00, 0xc0 };

void debugtext_init(void)
{
    const size_t size = ATLAS_COLUMNS * ATLAS_ROWS * BLOCK_BYTES;
    u8 *data = memalign(32, size);
    memset(data, 0, size);

    for (int glyph = 0; glyph < DEBUGFONT_GLYPHS; glyph++) {
        u8 *block = data + glyph * BLOCK_BYTES;
        for (int row = 0; row < 8; row++) {
            u8 bits = k_debugfont[glyph][row];
            for (int px = 0; px < 8; px += 2) {
                /* Two texels per byte, left texel in the high nibble. Lit
                 * pixels are full intensity; I4 also uses intensity as
                 * alpha, so unlit pixels are transparent. */
                u8 left = (bits >> px) & 1 ? 0xf0 : 0x00;
                u8 right = (bits >> (px + 1)) & 1 ? 0x0f : 0x00;
                block[row * 4 + px / 2] = left | right;
            }
        }
    }

    DCFlushRange(data, size);
    GX_InitTexObj(&s_texture, data, ATLAS_WIDTH, ATLAS_HEIGHT, GX_TF_I4, GX_CLAMP, GX_CLAMP,
                  GX_FALSE);
    GX_InitTexObjFilterMode(&s_texture, GX_NEAR, GX_NEAR); /* crisp pixels when scaled */
    GX_InvalidateTexAll();
}

static int glyph_index(char ch)
{
    int c = (unsigned char)ch;
    if (c < DEBUGFONT_FIRST || c >= DEBUGFONT_FIRST + DEBUGFONT_GLYPHS)
        c = '?';
    return c - DEBUGFONT_FIRST;
}

/* One draw call per string: count the visible glyphs, then send them all. */
static void draw_glyphs(f32 x, f32 y, f32 size, GXColor color, const char *text)
{
    int visible = 0;
    for (const char *p = text; *p; p++) {
        if (*p != ' ' && *p != '\n')
            visible++;
    }
    if (!draw2d_textured_begin(visible))
        return;

    const f32 du = 8.0f / ATLAS_WIDTH, dv = 8.0f / ATLAS_HEIGHT;
    f32 cx = x;

    for (const char *p = text; *p; p++) {
        if (*p == '\n') {
            cx = x;
            y += size;
            continue;
        }
        if (*p != ' ') {
            int glyph = glyph_index(*p);
            f32 u = (glyph % ATLAS_COLUMNS) * du;
            f32 v = (glyph / ATLAS_COLUMNS) * dv;
            draw2d_textured_quad(cx, y, size, size, u, v, u + du, v + dv, color);
        }
        cx += size;
    }
    draw2d_textured_end();
}

void debugtext_draw(f32 x, f32 y, int scale, GXColor color, const char *text)
{
    const f32 size = 8.0f * scale;
    draw2d_bind_texture(&s_texture);
    draw_glyphs(x + scale, y + scale, size, k_shadow, text);
    draw_glyphs(x, y, size, color, text);
}

void debugtext_printf(f32 x, f32 y, int scale, GXColor color, const char *format, ...)
{
    char buffer[256];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    debugtext_draw(x, y, scale, color, buffer);
}

#include <malloc.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "gfx/debugtext.h"
#include "gfx/draw2d.h"

/*
 * The font texture is IA4 (4-bit intensity, 4-bit alpha), 128 x 64 texels:
 * 16 x 8 cells of 8 x 8, 95 glyphs. Each glyph carries its own shadow, one
 * texel right and down, as black (intensity 0) at three-quarters alpha, so
 * text is one pass. Texture coordinates are in 128ths of the width (the
 * compact vertex format), so a cell is 8 across and 16 down.
 */
#define ATLAS_COLUMNS 16
#define ATLAS_ROWS    8
#define ATLAS_WIDTH   (ATLAS_COLUMNS * 8)
#define ATLAS_HEIGHT  (ATLAS_ROWS * 8)
#define TEXEL_LIT     0xff /* alpha 15, intensity 15 */
#define TEXEL_SHADOW  0xc0 /* alpha 12, intensity 0 */
#define CELL_U        8    /* a cell in 128ths of the width */
#define CELL_V        16   /* ...and of the height in the same units (64 tall) */

static GXTexObj s_texture;
static GXTexObj s_console_texture;

static bool lit(int glyph, int x, int y)
{
    return x >= 0 && y >= 0 && x < 8 && y < 8 && (k_debugfont[glyph][y] >> x) & 1;
}

/* Where texel (x, y) goes: GX's IA4 is tiled in 8 x 4 blocks of 32 bytes,
 * left to right, then down. */
static size_t tiled(int x, int y)
{
    return (size_t)(((y / 4) * (ATLAS_WIDTH / 8) + x / 8) * 32 + (y % 4) * 8 + x % 8);
}

void debugtext_init(void)
{
    const size_t size = ATLAS_WIDTH * ATLAS_HEIGHT;
    u8 *data = memalign(32, size);
    memset(data, 0, size);
    for (int glyph = 0; glyph < DEBUGFONT_GLYPHS; glyph++) {
        int cx = (glyph % ATLAS_COLUMNS) * 8, cy = (glyph / ATLAS_COLUMNS) * 8;
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 8; x++)
                data[tiled(cx + x, cy + y)] = lit(glyph, x, y)           ? TEXEL_LIT
                                              : lit(glyph, x - 1, y - 1) ? TEXEL_SHADOW
                                                                         : 0;
    }

    DCFlushRange(data, size);
    GX_InitTexObj(&s_texture, data, ATLAS_WIDTH, ATLAS_HEIGHT, GX_TF_IA4, GX_CLAMP, GX_CLAMP,
                  GX_FALSE);
    GX_InitTexObjFilterMode(&s_texture, GX_NEAR, GX_NEAR); /* crisp pixels when scaled */

    /* The console's font is baked offline, already in GX's layout. */
    DCFlushRange((void *)k_consolefont, sizeof k_consolefont);
    GX_InitTexObj(&s_console_texture, (void *)k_consolefont, 128, 128, GX_TF_IA4, GX_CLAMP,
                  GX_CLAMP, GX_FALSE);
    GX_InitTexObjFilterMode(&s_console_texture, GX_NEAR, GX_NEAR);
    GX_InvalidateTexAll();
}

static int glyph_index(char ch)
{
    int c = (unsigned char)ch;
    if (c < DEBUGFONT_FIRST || c >= DEBUGFONT_FIRST + DEBUGFONT_GLYPHS)
        c = '?';
    return c - DEBUGFONT_FIRST;
}

/* A font texture: cells of the same size, 16 to a row, from ' '. */
typedef struct Font {
    GXTexObj *texture;
    u8 cell_u, cell_v; /* a cell in the compact format's 128ths of the width */
} Font;

static const Font k_small = { &s_texture, CELL_U, CELL_V };
static const Font k_console = { &s_console_texture, 8, 16 }; /* 128 x 128 texels */

/* A position in the compact format's eighths of a unit. */
static s16 eighths(f32 v)
{
    return (s16)floorf(v * DRAW2D_EIGHTHS + 0.5f);
}

/* Glyph n of a line starts at x + n * advance; lines are height apart. */
static void draw(const Font *font, f32 x, f32 y, f32 advance, f32 height, GXColor color,
                 const char *text)
{
    /* One draw call per string: count the visible glyphs, then send them. */
    int visible = 0;
    for (const char *p = text; *p; p++) {
        if (*p != ' ' && *p != '\n')
            visible++;
    }
    draw2d_bind_compact(font->texture);
    if (!draw2d_compact_begin(visible))
        return;
    int column = 0, row = 0;
    for (const char *p = text; *p; p++) {
        if (*p == '\n') {
            column = 0;
            row++;
            continue;
        }
        if (*p != ' ') {
            int glyph = glyph_index(*p);
            u8 u = (u8)((glyph % ATLAS_COLUMNS) * font->cell_u);
            u8 v = (u8)((glyph / ATLAS_COLUMNS) * font->cell_v);
            s16 left = eighths(x + (f32)column * advance);
            s16 top = eighths(y + (f32)row * height);
            draw2d_compact_quad(left, top, (s16)(eighths(x + (f32)(column + 1) * advance) - left),
                                (s16)(eighths(y + (f32)(row + 1) * height) - top), u, v,
                                (u8)(u + font->cell_u), (u8)(v + font->cell_v), color);
        }
        column++;
    }
    GX_End();
}

void debugtext_draw_console(f32 x, f32 y, GXColor color, const char *text)
{
    draw(&k_console, floorf(x + 0.5f), floorf(y + 0.5f), 8.0f, 16.0f, color, text);
}

void debugtext_printf_console(f32 x, f32 y, GXColor color, const char *format, ...)
{
    char buffer[256];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    debugtext_draw_console(x, y, color, buffer);
}

void debugtext_draw(f32 x, f32 y, int scale, GXColor color, const char *text)
{
    f32 size = 8.0f * (f32)scale;
    draw(&k_small, floorf(x + 0.5f), floorf(y + 0.5f), size, size, color, text);
}

f32 debugtext_crisp_advance(void)
{
    return 8.0f * draw2d_pixel_width();
}

f32 debugtext_crisp_height(void)
{
    return 16.0f * draw2d_pixel_height();
}

void debugtext_draw_crisp(f32 x, f32 y, GXColor color, const char *text)
{
    draw(&k_small, draw2d_snap_x(x), draw2d_snap_y(y), debugtext_crisp_advance(),
         debugtext_crisp_height(), color, text);
}

void debugtext_printf_crisp(f32 x, f32 y, GXColor color, const char *format, ...)
{
    char buffer[256];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    debugtext_draw_crisp(x, y, color, buffer);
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

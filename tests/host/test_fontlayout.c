/* Tests for gfx/fontlayout.c: reading a .gfn and laying out text as MyGUI. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gfx/fontlayout.h"

#define TABLE     (FONTLAYOUT_HEADER + FONTLAYOUT_GLYPHS * 32)
#define ATLAS     64
#define FILE_SIZE (TABLE + ATLAS * ATLAS)

static uint8_t s_file[FILE_SIZE];

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static void putf(uint8_t *p, float f)
{
    uint32_t bits;
    memcpy(&bits, &f, sizeof bits);
    put32(p, bits);
}

static void glyph(int c, uint16_t x, uint16_t w, float advance, float bearing_x)
{
    uint8_t *g = s_file + FONTLAYOUT_HEADER + c * 32;
    put16(g, x);
    put16(g + 2, 1);
    put16(g + 4, w);
    put16(g + 6, 10);
    putf(g + 8, (float)w);
    putf(g + 12, 10.0f);
    putf(g + 16, advance);
    putf(g + 20, bearing_x);
    putf(g + 24, 4.0f);
}

/* Every letter 6 + 1 + 1 = 8 across ('i' 3.5), a space 4. */
static void make_font(void)
{
    memset(s_file, 0, sizeof s_file);
    memcpy(s_file, "GFNT", 4);
    put16(s_file + 4, 1);
    s_file[6] = 2;
    putf(s_file + 8, 16.0f);
    put16(s_file + 12, ATLAS);
    put16(s_file + 14, ATLAS);
    put32(s_file + 16, TABLE);
    put32(s_file + 20, ATLAS * ATLAS);
    s_file[24] = '|';
    for (int c = 'a'; c <= 'z'; c++)
        glyph(c, 1, 6, 7.0f, 1.0f);
    glyph('i', 1, 2, 2.5f, 1.0f);
    glyph(' ', 0, 0, 4.0f, 0.0f);
}

static void test_parse(void)
{
    FontData font;
    make_font();
    assert(fontlayout_parse(s_file, sizeof s_file, &font));
    assert(font.size == 16.0f && font.atlas_width == ATLAS && font.format == 2);
    assert(font.cursor == '|' && font.texel_offset == TABLE);
    assert(font.glyphs['a'].w == 6 && font.glyphs['a'].advance == 7.0f);
    assert(font.glyphs['a'].bearing_y == 4.0f);

    assert(!fontlayout_parse(s_file, TABLE - 1, &font)); /* too short */
    put32(s_file + 20, ATLAS * ATLAS + 1);               /* texels past the end */
    assert(!fontlayout_parse(s_file, sizeof s_file, &font));
    make_font();
    put16(s_file + 4, 2); /* another version */
    assert(!fontlayout_parse(s_file, sizeof s_file, &font));
    make_font();
    glyph('q', ATLAS - 2, 6, 7.0f, 1.0f); /* outside the atlas */
    assert(!fontlayout_parse(s_file, sizeof s_file, &font));
    make_font();
    s_file[0] = 'X';
    assert(!fontlayout_parse(s_file, sizeof s_file, &font));
}

static FontData loaded(void)
{
    FontData font;
    make_font();
    assert(fontlayout_parse(s_file, sizeof s_file, &font));
    return font;
}

static void test_width(void)
{
    FontData font = loaded();
    assert(fontlayout_full_advance(&font, 'a') == 8.0f);
    assert(fontlayout_width(&font, "ab", 2) == 16.0f);
    assert(fontlayout_width(&font, "a b", 3) == 20.0f);
    assert(fontlayout_width(&font, "ai", 2) == 12.0f); /* 11.5, rounded up */
    assert(fontlayout_width(&font, "", 0) == 0.0f);
}

static void line(const FontData *font, const char *text, float max, size_t want_len,
                 size_t want_next)
{
    size_t next = 99;
    size_t len = fontlayout_line(font, text, max, &next);
    if (len != want_len || next != want_next) {
        fprintf(stderr, "\"%s\" at %.0f: %zu, next %zu (want %zu, %zu)\n", text, max, len, next,
                want_len, want_next);
        exit(1);
    }
}

static void test_lines(void)
{
    FontData font = loaded();
    line(&font, "abc", -1.0f, 3, 3);
    line(&font, "ab\ncd", -1.0f, 2, 3);
    line(&font, "ab\r\ncd", -1.0f, 2, 4);
    line(&font, "ab\rcd", -1.0f, 2, 3);
    /* "aa bb": 16 + 4 + 16 = 36; at 30 it goes back to the space */
    line(&font, "aa bb", 30.0f, 2, 3);
    line(&font, "aa bb", 36.0f, 5, 5); /* exactly fits */
    /* the last space before the overflow */
    line(&font, "a b cc", 30.0f, 3, 4);
    /* no space: a long word isn't split */
    line(&font, "aaaaaa", 20.0f, 6, 6);
    line(&font, "aaaaaa bb", 20.0f, 6, 7);
    /* a tab counts as a space */
    line(&font, "aa\tbb", 30.0f, 2, 3);
    /* a space that overflows ends the line there */
    line(&font, "aaa bb", 24.0f, 3, 4);

    assert(fontlayout_count_lines(&font, "", -1.0f) == 1);
    assert(fontlayout_count_lines(&font, "aa", -1.0f) == 1);
    assert(fontlayout_count_lines(&font, "aa\nbb", -1.0f) == 2);
    assert(fontlayout_count_lines(&font, "aa\n", -1.0f) == 2);
    assert(fontlayout_count_lines(&font, "aa bb cc", 30.0f) == 3);
    assert(fontlayout_count_lines(&font, "aa bb cc", 40.0f) == 2);
    assert(fontlayout_count_lines(&font, "aa bb cc", 56.0f) == 1);
}

int main(void)
{
    test_parse();
    test_width();
    test_lines();
    printf("fontlayout: all tests passed\n");
    return 0;
}

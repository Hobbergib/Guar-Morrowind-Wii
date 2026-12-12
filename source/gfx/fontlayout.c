#include <math.h>
#include <string.h>

#include "gfx/fontlayout.h"

/* The file is big-endian; read it a byte at a time so this runs on a PC. */
static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)(p[0] << 8 | p[1]);
}

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static float bef(const uint8_t *p)
{
    uint32_t bits = be32(p);
    float f;
    memcpy(&f, &bits, sizeof f);
    return f;
}

bool fontlayout_parse(const uint8_t *file, size_t size, FontData *out)
{
    const size_t table = FONTLAYOUT_HEADER + FONTLAYOUT_GLYPHS * 32;
    if (size < table || memcmp(file, "GFNT", 4) != 0 || be16(file + 4) != FONTLAYOUT_VERSION)
        return false;
    out->format = file[6];
    out->size = bef(file + 8);
    out->atlas_width = be16(file + 12);
    out->atlas_height = be16(file + 14);
    out->texel_offset = be32(file + 16);
    out->texel_size = be32(file + 20);
    out->cursor = file[24];
    if (out->texel_offset < table || out->texel_offset > size ||
        out->texel_size > size - out->texel_offset || out->texel_offset % 32 != 0 ||
        out->atlas_width == 0 || out->atlas_height == 0 || !(out->size > 0.0f))
        return false;
    for (int i = 0; i < FONTLAYOUT_GLYPHS; i++) {
        const uint8_t *g = file + FONTLAYOUT_HEADER + i * 32;
        FontGlyph *glyph = &out->glyphs[i];
        glyph->x = be16(g);
        glyph->y = be16(g + 2);
        glyph->w = be16(g + 4);
        glyph->h = be16(g + 6);
        glyph->width = bef(g + 8);
        glyph->height = bef(g + 12);
        glyph->advance = bef(g + 16);
        glyph->bearing_x = bef(g + 20);
        glyph->bearing_y = bef(g + 24);
        if ((uint32_t)glyph->x + glyph->w > out->atlas_width ||
            (uint32_t)glyph->y + glyph->h > out->atlas_height)
            return false;
    }
    return true;
}

float fontlayout_full_advance(const FontData *font, unsigned char c)
{
    const FontGlyph *g = &font->glyphs[c];
    return g->bearing_x + g->advance;
}

float fontlayout_width(const FontData *font, const char *text, size_t len)
{
    float width = 0.0f;
    for (size_t i = 0; i < len; i++)
        width += fontlayout_full_advance(font, (unsigned char)text[i]);
    return ceilf(width);
}

size_t fontlayout_line(const FontData *font, const char *text, float max_width, size_t *next)
{
    float width = 0.0f;
    size_t space = 0; /* where the last space or tab is */
    bool have_space = false;
    size_t i = 0;
    for (; text[i] != '\0'; i++) {
        unsigned char c = (unsigned char)text[i];
        if (c == '\n' || c == '\r') {
            *next = i + 1 + (c == '\r' && text[i + 1] == '\n');
            return i;
        }
        if (c == ' ' || c == '\t') {
            space = i;
            have_space = true;
        }
        float advance = fontlayout_full_advance(font, c);
        if (max_width >= 0.0f && width + advance > max_width && have_space) {
            *next = space + 1;
            return space;
        }
        width += advance;
    }
    *next = i;
    return i;
}

int fontlayout_count_lines(const FontData *font, const char *text, float max_width)
{
    int lines = 1;
    size_t at = 0;
    for (;;) {
        size_t next;
        fontlayout_line(font, text + at, max_width, &next);
        if (text[at + next] == '\0') {
            /* a line break as the last character starts one more line */
            if (next > 0 && (text[at + next - 1] == '\n' || text[at + next - 1] == '\r'))
                lines++;
            return lines;
        }
        at += next;
        lines++;
    }
}

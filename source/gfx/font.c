#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "core/arena.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "core/settings.h"
#include "gfx/draw2d.h"
#include "gfx/font.h"

#define GAME_FONT "fonts/default.gfn"

struct Font {
    FontData data;
    GXTexObj texture;
    f32 inv_width, inv_height; /* 1 / the atlas's size, for texture coordinates */
    bool ready;
};

/* The menu fonts Options offers, by ui.font's value. */
#define MENU_FONTS   6
#define DEFAULT_MENU 4 /* Fira Sans: even strokes that hold up on a TV */
static const char *const k_menu_names[MENU_FONTS] = {
    "magiccards", "gothic", "gothiclarge", "alegreya", "fira", "montserrat",
};
static const char *const k_menu_labels[MENU_FONTS] = {
    "Magic Cards",   "Century Gothic", "Century Gothic large",
    "Alegreya Sans", "Fira Sans",      "Montserrat",
};

static Font s_game, s_menu;
static int s_menu_choice = DEFAULT_MENU;
static int s_menu_loaded = -1; /* which choice s_menu holds (or failed to) */
static void *s_menu_block;     /* the menu font's block, for its biggest file */
static u32 s_menu_capacity;

static void menu_path(int choice, char *buf, size_t size)
{
    snprintf(buf, size, "fonts/menu/%s.gfn", k_menu_names[choice]);
}

/* Reads a .gfn into block (size bytes free) and sets the font up. */
static bool load(Font *font, const char *name, void *block, u32 capacity)
{
    u32 size = gamedata_size(name);
    font->ready = false;
    if (size == 0 || size > capacity)
        return false;
    Arena arena;
    arena_init(&arena, "font", block, capacity);
    const u8 *file = gamedata_load(name, &arena, NULL);
    FontData *d = &font->data;
    if (!file || !fontlayout_parse(file, size, d) || d->format != GX_TF_IA4 ||
        d->texel_size < (u32)d->atlas_width * d->atlas_height)
        return false;
    GX_InitTexObj(&font->texture, (void *)(file + d->texel_offset), d->atlas_width, d->atlas_height,
                  GX_TF_IA4, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_InitTexObjFilterMode(&font->texture, GX_LINEAR, GX_LINEAR);
    font->inv_width = 1.0f / (f32)d->atlas_width;
    font->inv_height = 1.0f / (f32)d->atlas_height;
    font->ready = true;
    log_info("font", "%s: size %.0f, a %u x %u atlas, %u bytes", name, (double)d->size,
             d->atlas_width, d->atlas_height, (unsigned)size);
    return true;
}

void font_init(void)
{
    settings_add_choice("ui.font", &s_menu_choice, k_menu_names, k_menu_labels, MENU_FONTS,
                        "the menus' font");

    u32 size = gamedata_size(GAME_FONT);
    if (size == 0) {
        log_info("font", "no %s in the data: the game's text uses the debug font", GAME_FONT);
    } else {
        /* Kept for the whole run: one block, never freed. */
        void *block = memalign(32, size);
        if (!load(&s_game, GAME_FONT, block, size)) {
            log_warn("font", "%s couldn't be read; the game's text uses the debug font", GAME_FONT);
            free(block);
        }
    }

    /* One block for whichever menu font is chosen: the biggest's size. */
    for (int i = 0; i < MENU_FONTS; i++) {
        char path[48];
        menu_path(i, path, sizeof path);
        u32 s = gamedata_size(path);
        if (s > s_menu_capacity)
            s_menu_capacity = s;
    }
    if (s_menu_capacity > 0)
        s_menu_block = memalign(32, s_menu_capacity);
    else
        log_info("font", "no fonts/menu/ in the data: the menus use the game's font");
    font_update(); /* the default, for the loading screen; settings.cfg may change it */
}

void font_update(void)
{
    if (s_menu_choice == s_menu_loaded || !s_menu_block)
        return;
    s_menu_loaded = s_menu_choice;
    char path[48];
    menu_path(s_menu_choice, path, sizeof path);
    /* The GPU finished last frame's text before this frame began. */
    if (!load(&s_menu, path, s_menu_block, s_menu_capacity))
        log_warn("font", "%s couldn't be read; the menus use the game's font", path);
    GX_InvalidateTexAll(); /* the same memory now holds another atlas */
}

const Font *font_game(void)
{
    return s_game.ready ? &s_game : NULL;
}

const Font *font_menu(void)
{
    return s_menu.ready ? &s_menu : font_game();
}

const char *font_menu_name(void)
{
    return s_menu.ready ? k_menu_names[s_menu_loaded] : s_game.ready ? "game" : "none";
}

const FontData *font_data(const Font *font)
{
    return &font->data;
}

f32 font_line_height(const Font *font)
{
    return font->data.size;
}

f32 font_text_width(const Font *font, const char *text)
{
    const char *end = strchr(text, '\n');
    return fontlayout_width(&font->data, text, end ? (size_t)(end - text) : strlen(text));
}

static bool visible(const Font *font, unsigned char c)
{
    const FontGlyph *g = &font->data.glyphs[c];
    return g->w > 0 && g->h > 0 && g->width > 0.0f && g->height > 0.0f;
}

/* Lays text out from (x, y), scale times its size; with draw, emits its
 * quads too. Returns how many glyphs it shows; *height is the height of
 * its lines. */
static int lay_out(const Font *font, f32 x, f32 y, f32 scale, f32 max_width, GXColor color,
                   const char *text, bool draw, f32 *height)
{
    const FontData *d = &font->data;
    int count = 0;
    f32 top = y;
    size_t at = 0;
    for (;;) {
        size_t next;
        size_t len = fontlayout_line(d, text + at, max_width, &next);
        f32 pen = x;
        for (size_t i = 0; i < len; i++) {
            unsigned char c = (unsigned char)text[at + i];
            const FontGlyph *g = &d->glyphs[c];
            if (visible(font, c)) {
                if (draw)
                    draw2d_textured_quad(
                        pen + g->bearing_x * scale, top + g->bearing_y * scale, g->width * scale,
                        g->height * scale, g->x * font->inv_width, g->y * font->inv_height,
                        (g->x + g->w) * font->inv_width, (g->y + g->h) * font->inv_height, color);
                count++;
            }
            pen += (g->bearing_x + g->advance) * scale;
        }
        top += d->size * scale;
        if (text[at + next] == '\0')
            break;
        at += next;
    }
    *height = top - y;
    return count;
}

void font_text_size(const Font *font, const char *text, f32 max_width, f32 *width, f32 *height)
{
    const FontData *d = &font->data;
    *width = 0.0f;
    *height = 0.0f;
    size_t at = 0;
    for (;;) {
        size_t next;
        size_t len = fontlayout_line(d, text + at, max_width, &next);
        *width = fmaxf(*width, fontlayout_width(d, text + at, len));
        *height += d->size;
        if (text[at + next] == '\0')
            break;
        at += next;
    }
}

static f32 draw_at(const Font *font, f32 x, f32 y, f32 scale, f32 max_width, GXColor color,
                   const char *text)
{
    x = floorf(x + 0.5f);
    y = floorf(y + 0.5f);
    f32 height;
    /* One draw call needs the number of quads up front. */
    int count = lay_out(font, x, y, scale, max_width, color, text, false, &height);
    if (count == 0)
        return height;
    draw2d_bind_texture((GXTexObj *)&font->texture);
    if (!draw2d_textured_begin(count))
        return height;
    lay_out(font, x, y, scale, max_width, color, text, true, &height);
    draw2d_textured_end();
    return height;
}

f32 font_draw(const Font *font, f32 x, f32 y, f32 max_width, GXColor color, const char *text)
{
    return draw_at(font, x, y, 1.0f, max_width, color, text);
}

f32 font_draw_scaled(const Font *font, f32 x, f32 y, f32 scale, GXColor color, const char *text)
{
    return draw_at(font, x, y, scale, -1.0f, color, text);
}

void font_draw_centered(const Font *font, f32 x, f32 y, GXColor color, const char *text)
{
    font_draw(font, x - font_text_width(font, text) * 0.5f, y, -1.0f, color, text);
}

#include <stdio.h>
#include <string.h>

#include "core/arena.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "core/mem2.h"
#include "core/settings.h"
#include "gfx/draw2d.h"
#include "gfx/font.h"
#include "gfx/texture.h"
#include "ui/uiskin.h"
#include "ui/uitext.h"

#define SKIN_MEMORY (64 * 1024)

/* The pieces, in tools/converter/uiskin.py's order. */
enum {
    EDGE_TOP,
    EDGE_BOTTOM,
    EDGE_LEFT,
    EDGE_RIGHT,
    CORNER_TL,
    CORNER_TR,
    CORNER_BL,
    CORNER_BR,
    FRAME_PIECES
};
typedef enum Frame { FRAME_THICK, FRAME_THIN, FRAME_BUTTON, FRAME_COUNT } Frame;
enum {
    HB_MIDDLE = FRAME_COUNT * FRAME_PIECES,
    HB_TOP,
    HB_BOTTOM,
    HB_LEFT,
    HB_RIGHT,
    HB_TL,
    HB_TR,
    HB_BL,
    HB_BR,
    DIVIDER,
    PIECE_COUNT
};

static const char *const k_frames[FRAME_COUNT] = { "thick_border", "thin_border", "button_frame" };
static const char *const k_frame_parts[FRAME_PIECES] = {
    "top",
    "bottom",
    "left",
    "right",
    "top_left_corner",
    "top_right_corner",
    "bottom_left_corner",
    "bottom_right_corner",
};
static const char *const k_others[PIECE_COUNT - HB_MIDDLE] = {
    "head_block_middle",
    "head_block_top",
    "head_block_bottom",
    "head_block_left",
    "head_block_right",
    "head_block_top_left_corner",
    "head_block_top_right_corner",
    "head_block_bottom_left_corner",
    "head_block_bottom_right_corner",
    "divider",
};

/* How much of the world shows through the menus, in percent: OpenMW's menu
 * transparency (its 0.84 is the rest). None unless Options says so: on a TV
 * solid menus read better (the maintainer's choice). */
static int s_transparency;

static const GXColor k_white = { 255, 255, 255, 255 };

typedef struct Piece {
    GXTexObj texture;
    f32 w, h;
} Piece;

static Piece s_pieces[PIECE_COUNT];
static bool s_ready;

static void piece_name(int i, char *out, size_t size)
{
    if (i < HB_MIDDLE)
        snprintf(out, size, "ui/%s_%s.gtx", k_frames[i / FRAME_PIECES],
                 k_frame_parts[i % FRAME_PIECES]);
    else
        snprintf(out, size, "ui/%s.gtx", k_others[i - HB_MIDDLE]);
}

void uiskin_init(void)
{
    settings_add_int("ui.transparency", &s_transparency, 0, 100,
                     "how much shows through the menus, in percent (0: nothing; OpenMW's is 16)");
    void *memory = mem2_take(SKIN_MEMORY, "window pieces");
    if (!memory)
        return;
    Arena arena;
    arena_init(&arena, "uiskin", memory, SKIN_MEMORY);
    for (int i = 0; i < PIECE_COUNT; i++) {
        char name[64];
        piece_name(i, name, sizeof name);
        size_t size = 0;
        void *file = gamedata_load(name, &arena, &size);
        if (!file || !texture_init_gtx(&s_pieces[i].texture, file, size, NULL)) {
            log_info("uiskin", "no %s in the pack: menus drawn plain (build the pack again)", name);
            return;
        }
        s_pieces[i].w = (f32)GX_GetTexObjWidth(&s_pieces[i].texture);
        s_pieces[i].h = (f32)GX_GetTexObjHeight(&s_pieces[i].texture);
    }
    GX_InvalidateTexAll();
    s_ready = true;
    log_info("uiskin", "%d window pieces, %u KB", PIECE_COUNT, (unsigned)(arena.used / 1024));
}

bool uiskin_ready(void)
{
    return s_ready;
}

/* A piece over a rect, repeated along it as MyGUI's TileRect (one texel a
 * canvas unit). */
static void tile(int piece, f32 x, f32 y, f32 w, f32 h)
{
    if (w <= 0.0f || h <= 0.0f)
        return;
    const Piece *p = &s_pieces[piece];
    draw2d_bind_texture((GXTexObj *)&p->texture);
    draw2d_textured_rect(x, y, w, h, 0.0f, 0.0f, w / p->w, h / p->h, k_white);
}

/* The eight pieces of a border around a rect (MW_Box's layout): corners
 * their own size, edges along the sides between them. */
static void frame(Frame f, f32 x, f32 y, f32 w, f32 h)
{
    int base = (int)f * FRAME_PIECES;
    f32 t = s_pieces[base + EDGE_TOP].h, b = s_pieces[base + EDGE_BOTTOM].h;
    f32 l = s_pieces[base + EDGE_LEFT].w, r = s_pieces[base + EDGE_RIGHT].w;
    tile(base + EDGE_TOP, x + l, y, w - l - r, t);
    tile(base + EDGE_BOTTOM, x + l, y + h - b, w - l - r, b);
    tile(base + EDGE_LEFT, x, y + t, l, h - t - b);
    tile(base + EDGE_RIGHT, x + w - r, y + t, r, h - t - b);
    tile(base + CORNER_TL, x, y, l, t);
    tile(base + CORNER_TR, x + w - r, y, r, t);
    tile(base + CORNER_BL, x, y + h - b, l, b);
    tile(base + CORNER_BR, x + w - r, y + h - b, r, b);
}

GXColor uiskin_background(void)
{
    return (GXColor){ 0, 0, 0, (u8)((100 - s_transparency) * 255 / 100) };
}

void uiskin_window(f32 x, f32 y, f32 w, f32 h)
{
    draw2d_rect(x, y, w, h, uiskin_background());
    if (s_ready)
        frame(FRAME_THICK, x, y, w, h);
    else
        draw2d_rect_outline(x, y, w, h, 2.0f, uitext_color(UI_BORDER));
}

void uiskin_box(f32 x, f32 y, f32 w, f32 h)
{
    if (s_ready)
        frame(FRAME_THIN, x, y, w, h);
    else
        draw2d_rect_outline(x, y, w, h, 1.0f, uitext_color(UI_BORDER));
}

void uiskin_button(f32 x, f32 y, f32 w, f32 h)
{
    if (s_ready)
        frame(FRAME_BUTTON, x, y, w, h);
    else
        draw2d_rect_outline(x, y, w, h, 1.0f, uitext_color(UI_BORDER));
}

void uiskin_divider(f32 x, f32 y, f32 w)
{
    if (s_ready)
        tile(DIVIDER, x, y, w, s_pieces[DIVIDER].h);
    else
        draw2d_rect(x, y, w, 1.0f, uitext_color(UI_BORDER));
}

/* HB_ALL: a head block (2-texel edges around the middle) over a rect. */
static void head_block(f32 x, f32 y, f32 w, f32 h)
{
    if (w < 4.0f)
        return;
    tile(HB_MIDDLE, x + 2.0f, y + 2.0f, w - 4.0f, h - 4.0f);
    tile(HB_TOP, x + 2.0f, y, w - 4.0f, 2.0f);
    tile(HB_BOTTOM, x + 2.0f, y + h - 2.0f, w - 4.0f, 2.0f);
    tile(HB_LEFT, x, y + 2.0f, 2.0f, h - 4.0f);
    tile(HB_RIGHT, x + w - 2.0f, y + 2.0f, 2.0f, h - 4.0f);
    tile(HB_TL, x, y, 2.0f, 2.0f);
    tile(HB_TR, x + w - 2.0f, y, 2.0f, 2.0f);
    tile(HB_BL, x, y + h - 2.0f, 2.0f, 2.0f);
    tile(HB_BR, x + w - 2.0f, y + h - 2.0f, 2.0f, 2.0f);
}

void uiskin_caption(f32 x, f32 y, f32 w, const char *title)
{
    /* MW_Caption: the title, with a head block each side of it, a gap of
     * the title's own between, in the menus' font like all their text. */
    const f32 gap = 8.0f;
    f32 text_w = uitext_width(title), line_h = uitext_line_height();
    f32 middle = x + w * 0.5f;
    f32 text_left = middle - text_w * 0.5f - gap, text_right = middle + text_w * 0.5f + gap;
    f32 text_y = y + (UISKIN_CAPTION_H - line_h) * 0.5f;
    if (s_ready) {
        head_block(x, y, text_left - x, UISKIN_CAPTION_H);
        head_block(text_right, y, x + w - text_right, UISKIN_CAPTION_H);
    }
    uitext_draw_centered(middle, text_y, uitext_color(UI_HEADER), title);
}

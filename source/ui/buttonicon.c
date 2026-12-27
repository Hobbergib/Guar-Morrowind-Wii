#include <malloc.h>
#include <math.h>
#include <string.h>

#include "gfx/draw2d.h"
#include "ui/buttonicon.h"
#include "ui/uitext.h"

#define CIRCLE 32 /* the circle texture's size, texels */
#define LABEL_SCALE                                                             \
    0.8f /* a label's size, of the menus' text: fits a circle as tall as a line \
          */

typedef enum Shape { SHAPE_NONE, SHAPE_CIRCLE, SHAPE_PILL, SHAPE_DPAD } Shape;

typedef struct Icon {
    Shape shape;
    const char *label;
    GXColor color, text;
} Icon;

#define WHITE  { 235, 235, 235, 255 }
#define GREY   { 150, 150, 160, 255 }
#define DARK   { 40, 40, 45, 255 }
#define GREEN  { 0, 160, 110, 255 }
#define RED    { 200, 40, 40, 255 }
#define PURPLE { 110, 80, 170, 255 }
#define INK    { 20, 20, 20, 255 }
#define PAPER  { 255, 255, 255, 255 }

/* clang-format off: one line a button */
static const Icon k_gamecube[ACTION_COUNT] = {
    [ACTION_ACTIVATE] = { SHAPE_CIRCLE, "A", GREEN, PAPER },
    [ACTION_BACK] = { SHAPE_CIRCLE, "B", RED, PAPER },
    [ACTION_MENU] = { SHAPE_PILL, "START", GREY, INK },
    [ACTION_JUMP] = { SHAPE_PILL, "X", GREY, INK },
    [ACTION_TAB_PREV] = { SHAPE_PILL, "L", GREY, INK },
    [ACTION_TAB_NEXT] = { SHAPE_PILL, "R", GREY, INK },
    [ACTION_ATTACK] = { SHAPE_PILL, "R", GREY, INK },
    [ACTION_JOURNAL] = { SHAPE_PILL, "L", GREY, INK },
    [ACTION_QUESTS] = { SHAPE_PILL, "X", GREY, INK },
    [ACTION_TOPICS] = { SHAPE_PILL, "Y", GREY, INK },
    [ACTION_SHOW_ALL] = { SHAPE_PILL, "Z", PURPLE, PAPER },
    [ACTION_UI_UP] = { SHAPE_DPAD, NULL, GREY, WHITE },
    [ACTION_UI_DOWN] = { SHAPE_DPAD, NULL, GREY, WHITE },
    [ACTION_UI_LEFT] = { SHAPE_DPAD, NULL, GREY, WHITE },
    [ACTION_UI_RIGHT] = { SHAPE_DPAD, NULL, GREY, WHITE },
};

static const Icon k_wiimote[ACTION_COUNT] = {
    [ACTION_ACTIVATE] = { SHAPE_CIRCLE, "A", WHITE, INK },
    [ACTION_BACK] = { SHAPE_PILL, "B", WHITE, INK },
    [ACTION_MENU] = { SHAPE_CIRCLE, "+", WHITE, INK },
    [ACTION_TAB_PREV] = { SHAPE_CIRCLE, "1", WHITE, INK },
    [ACTION_TAB_NEXT] = { SHAPE_CIRCLE, "2", WHITE, INK },
    [ACTION_ATTACK] = { SHAPE_PILL, "B", WHITE, INK },
    [ACTION_JOURNAL] = { SHAPE_CIRCLE, "-", WHITE, INK },
    [ACTION_QUESTS] = { SHAPE_CIRCLE, "1", WHITE, INK },
    [ACTION_TOPICS] = { SHAPE_CIRCLE, "2", WHITE, INK },
    [ACTION_SHOW_ALL] = { SHAPE_CIRCLE, "-", WHITE, INK },
    [ACTION_UI_UP] = { SHAPE_DPAD, NULL, WHITE, DARK },
    [ACTION_UI_DOWN] = { SHAPE_DPAD, NULL, WHITE, DARK },
    [ACTION_UI_LEFT] = { SHAPE_DPAD, NULL, WHITE, DARK },
    [ACTION_UI_RIGHT] = { SHAPE_DPAD, NULL, WHITE, DARK },
};

static const Icon k_classic[ACTION_COUNT] = {
    [ACTION_ACTIVATE] = { SHAPE_CIRCLE, "a", WHITE, INK },
    [ACTION_BACK] = { SHAPE_CIRCLE, "b", WHITE, INK },
    [ACTION_MENU] = { SHAPE_CIRCLE, "+", WHITE, INK },
    [ACTION_JUMP] = { SHAPE_CIRCLE, "x", WHITE, INK },
    [ACTION_TAB_PREV] = { SHAPE_PILL, "ZL", GREY, INK },
    [ACTION_TAB_NEXT] = { SHAPE_PILL, "ZR", GREY, INK },
    [ACTION_ATTACK] = { SHAPE_PILL, "R", GREY, INK },
    [ACTION_JOURNAL] = { SHAPE_CIRCLE, "-", WHITE, INK },
    [ACTION_QUESTS] = { SHAPE_CIRCLE, "x", WHITE, INK },
    [ACTION_TOPICS] = { SHAPE_CIRCLE, "y", WHITE, INK },
    [ACTION_SHOW_ALL] = { SHAPE_CIRCLE, "-", WHITE, INK },
    [ACTION_UI_UP] = { SHAPE_DPAD, NULL, WHITE, DARK },
    [ACTION_UI_DOWN] = { SHAPE_DPAD, NULL, WHITE, DARK },
    [ACTION_UI_LEFT] = { SHAPE_DPAD, NULL, WHITE, DARK },
    [ACTION_UI_RIGHT] = { SHAPE_DPAD, NULL, WHITE, DARK },
};
/* clang-format on */

static const Icon k_nunchuk_jump = { SHAPE_CIRCLE, "C", WHITE, INK };

static u8 s_circle[CIRCLE * CIRCLE] __attribute__((aligned(32)));
static GXTexObj s_circle_tex;

/* GX's IA4 tiles: 8 x 4 texels, 32 bytes, left to right, then down. */
static size_t tiled(int x, int y)
{
    return (size_t)(((y / 4) * (CIRCLE / 8) + x / 8) * 32 + (y % 4) * 8 + x % 8);
}

void buttonicon_init(void)
{
    /* White, with its edge's coverage (4 x 4 samples a texel) as alpha. */
    const float r = CIRCLE * 0.5f - 0.5f, c = CIRCLE * 0.5f;
    for (int y = 0; y < CIRCLE; y++) {
        for (int x = 0; x < CIRCLE; x++) {
            int inside = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    float dx = (float)x + ((float)sx + 0.5f) / 4.0f - c;
                    float dy = (float)y + ((float)sy + 0.5f) / 4.0f - c;
                    inside += dx * dx + dy * dy <= r * r;
                }
            s_circle[tiled(x, y)] = (u8)((inside * 15 / 16) << 4 | 0x0F);
        }
    }
    DCFlushRange(s_circle, sizeof s_circle);
    GX_InitTexObj(&s_circle_tex, s_circle, CIRCLE, CIRCLE, GX_TF_IA4, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_InitTexObjFilterMode(&s_circle_tex, GX_LINEAR, GX_LINEAR);
}

static const Icon *icon_for(InputDevice device, InputAction action)
{
    if (action < 0 || action >= ACTION_COUNT)
        return NULL;
    const Icon *icon;
    switch (device) {
    case INPUT_DEVICE_WIIMOTE: icon = &k_wiimote[action]; break;
    case INPUT_DEVICE_WIIMOTE_NUNCHUK:
        icon = action == ACTION_JUMP ? &k_nunchuk_jump : &k_wiimote[action];
        break;
    case INPUT_DEVICE_CLASSIC: icon = &k_classic[action]; break;
    default: icon = &k_gamecube[action]; break;
    }
    return icon->shape != SHAPE_NONE ? icon : NULL;
}

bool buttonicon_has(InputDevice device, InputAction action)
{
    return icon_for(device, action) != NULL;
}

float buttonicon_width(InputDevice device, InputAction action, float h)
{
    const Icon *icon = icon_for(device, action);
    if (!icon)
        return 0.0f;
    if (icon->shape != SHAPE_PILL)
        return h;
    float w = floorf(uitext_width_scaled(icon->label, LABEL_SCALE) + h * 0.7f + 0.5f);
    return w > h ? w : h;
}

/* A dim cross, with arms lit. */
void buttonicon_draw_dpad(float x, float y, float h, bool up, bool down, bool left, bool right)
{
    const GXColor cross = { 105, 105, 115, 255 }, lit = { 250, 250, 250, 255 };
    float t = floorf(h / 3.0f + 0.5f); /* whole pixels: crisp edges */
    x += floorf((h - 3.0f * t) * 0.5f);
    y += floorf((h - 3.0f * t) * 0.5f);
    h = 3.0f * t;
    draw2d_rect(x + t, y, t, h, cross);
    draw2d_rect(x, y + t, h, t, cross);
    if (up)
        draw2d_rect(x + t, y, t, t, lit);
    if (down)
        draw2d_rect(x + t, y + 2.0f * t, t, t, lit);
    if (left)
        draw2d_rect(x, y + t, t, t, lit);
    if (right)
        draw2d_rect(x + 2.0f * t, y + t, t, t, lit);
}

float buttonicon_draw(float x, float y, float h, InputDevice device, InputAction action)
{
    const Icon *icon = icon_for(device, action);
    if (!icon)
        return 0.0f;
    float w = buttonicon_width(device, action, h);
    if (icon->shape == SHAPE_DPAD) {
        buttonicon_draw_dpad(x, y, h, action == ACTION_UI_UP, action == ACTION_UI_DOWN,
                             action == ACTION_UI_LEFT, action == ACTION_UI_RIGHT);
        return w;
    }
    /* A circle, or a pill: the circle's halves as its ends, its middle
     * column stretched between them. */
    draw2d_bind_texture(&s_circle_tex);
    float half = h * 0.5f;
    if (draw2d_textured_begin(icon->shape == SHAPE_PILL ? 3 : 1)) {
        if (icon->shape == SHAPE_PILL) {
            draw2d_textured_quad(x, y, half, h, 0.0f, 0.0f, 0.5f, 1.0f, icon->color);
            draw2d_textured_quad(x + half, y, w - h, h, 0.5f, 0.0f, 0.5f, 1.0f, icon->color);
            draw2d_textured_quad(x + w - half, y, half, h, 0.5f, 0.0f, 1.0f, 1.0f, icon->color);
        } else {
            draw2d_textured_quad(x, y, h, h, 0.0f, 0.0f, 1.0f, 1.0f, icon->color);
        }
        draw2d_textured_end();
    }
    uitext_draw_in(x, y, w, h, LABEL_SCALE, icon->text, icon->label);
    return w;
}

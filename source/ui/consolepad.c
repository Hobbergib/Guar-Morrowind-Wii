#include <stdio.h>

#include "core/console.h"
#include "gfx/debugtext.h"
#include "gfx/draw2d.h"
#include "input/input.h"
#include "ui/consolepad.h"
#include "ui/focus.h"
#include "ui/menu.h"
#include "ui/padkeys.h"
#include "ui/uiskin.h"
#include "ui/uitext.h"

#define TOP      196.0f /* under the console's output (gfx/consoleview.c) */
#define KEYS_H   206.0f
#define GAP      4.0f
#define MAX_KEYS 96
#define CHAR_W   8.0f /* the console's font */

static const GXColor k_key = { 0x28, 0x20, 0x16, 0xf0 };
static const GXColor k_label = { 0xf0, 0xe6, 0xd2, 0xff };

static bool s_open;
static int s_focus;
static f32 s_scroll_carry; /* the stick's scrolling, less the whole lines done */
static char s_focus_text[64];

void consolepad_open(void)
{
    console_set_open(true);
    s_open = true;
    s_focus = 0;
}

bool consolepad_is_open(void)
{
    if (s_open && !console_is_open())
        s_open = false; /* closed another way (the USB keyboard) */
    return s_open;
}

float consolepad_top(void)
{
    return TOP;
}

static int layout(UiRect *rects)
{
    int n = padkeys_count();
    if (n > MAX_KEYS)
        n = MAX_KEYS;
    padkeys_layout(rects, UI_SAFE_X, TOP, UI_WIDTH - 2.0f * UI_SAFE_X, KEYS_H, GAP);
    return n;
}

void consolepad_update(void)
{
    if (!consolepad_is_open())
        return;
    UiRect rects[MAX_KEYS];
    int n = layout(rects);
    f32 px, py;
    if (menu_pointer(&px, &py)) {
        int at = focus_at(rects, n, px, py);
        if (at >= 0)
            s_focus = at;
    }
    static const struct {
        InputAction action;
        int dx, dy;
    } k_moves[] = { { ACTION_UI_LEFT, -1, 0 },
                    { ACTION_UI_RIGHT, 1, 0 },
                    { ACTION_UI_UP, 0, -1 },
                    { ACTION_UI_DOWN, 0, 1 } };
    for (int i = 0; i < 4; i++)
        if (menu_repeat(k_moves[i].action))
            s_focus = focus_move(rects, n, s_focus, k_moves[i].dx, k_moves[i].dy, true);
    if (menu_repeat(ACTION_ACTIVATE))
        padkeys_press(s_focus);
    if (menu_repeat(ACTION_BACK))
        console_key(CONSOLE_KEY_BACKSPACE);
    if (menu_repeat(ACTION_TAB_PREV))
        console_key(CONSOLE_KEY_UP);
    if (menu_repeat(ACTION_TAB_NEXT))
        console_key(CONSOLE_KEY_DOWN);
    if (input_pressed(ACTION_JUMP))
        console_key(CONSOLE_KEY_ENTER);
    /* The stick (the D-pad moves between keys) scrolls the output: pushed
     * forward, back to older lines, up to 30 lines a second at 60 frames. */
    f32 push = input_move_y();
    s_scroll_carry = push != 0.0f ? s_scroll_carry + push * 0.5f : 0.0f;
    int lines = (int)s_scroll_carry;
    if (lines != 0) {
        console_scroll(lines);
        s_scroll_carry -= (f32)lines;
    }
    if (input_pressed(ACTION_MENU)) {
        console_set_open(false);
        s_open = false;
    }
    input_consume(); /* the game doesn't see it */
}

void consolepad_draw(void)
{
    if (!consolepad_is_open())
        return;
    UiRect rects[MAX_KEYS];
    int n = layout(rects);
    f32 left = draw2d_left(), right = draw2d_right();
    draw2d_rect(left, TOP - GAP, right - left, KEYS_H + 2.0f * GAP, uiskin_background());
    for (int i = 0; i < n; i++) {
        const UiRect *r = &rects[i];
        if (i == s_focus)
            menu_draw_focus(r->x, r->y, r->w, r->h);
        else
            draw2d_rect(r->x, r->y, r->w, r->h, k_key);
        const char *label = padkeys_label(i);
        f32 w = 0.0f;
        for (const char *c = label; *c; c++)
            w += CHAR_W;
        debugtext_draw_console(r->x + (r->w - w) * 0.5f,
                               r->y + (r->h - (f32)DEBUGTEXT_CONSOLE_LINE) * 0.5f,
                               i == s_focus ? uitext_color(UI_OVER) : k_label, label);
    }
    static const MenuHint hints[] = {
        { ACTION_ACTIVATE, "Type" },    { ACTION_BACK, "Delete" }, { ACTION_TAB_PREV, "" },
        { ACTION_TAB_NEXT, "History" }, { ACTION_JUMP, "Enter" },  { ACTION_MENU, "Close" },
        { ACTION_COUNT, NULL },
    };
    menu_draw_hints(hints);
}

const char *consolepad_focus_text(void)
{
    if (!consolepad_is_open())
        s_focus_text[0] = '\0';
    else
        snprintf(s_focus_text, sizeof s_focus_text, "Console keys: %s", padkeys_label(s_focus));
    return s_focus_text;
}

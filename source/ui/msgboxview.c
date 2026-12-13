#include <stdio.h>

#include "gfx/draw2d.h"
#include "input/input.h"
#include "ui/focus.h"
#include "ui/menu.h"
#include "ui/msgbox.h"
#include "ui/msgboxview.h"
#include "ui/uitext.h"

/* InteractiveMessageBox's paddings. */
#define TEXT_WIDTH      400.0f
#define TEXT_PAD        10.0f /* between the text and the box */
#define TEXT_BUTTON_PAD 10.0f /* between the text and the buttons */
#define BUTTON_LEFT_PAD 10.0f /* between buttons in a row */
#define BUTTON_TOP_PAD  10.0f /* between buttons one under another */
#define LABEL_LEFT_PAD  12.0f /* a label in its button */
#define LABEL_TOP_PAD   4.0f
#define BUTTON_MAIN_PAD 10.0f /* between the buttons and the box's bottom */
#define BORDER          4.0f
#define BUTTON_GAP      6.0f /* between the box and the hint bar */

typedef struct Layout {
    UiRect box, text;
    UiRect buttons[MSGBOX_BUTTONS];
    int count;
} Layout;

static char s_focus_text[96];
static Layout s_layout; /* 4 KB of rectangles: not on the stack */

static void lay_out(Layout *l)
{
    int count = msgbox_button_count();
    l->count = count;
    f32 max_text = UI_WIDTH - 2.0f * UI_SAFE_X - 3.0f * TEXT_PAD - 2.0f * BORDER;
    f32 text_w, text_h;
    uitext_size(msgbox_text(), TEXT_WIDTH < max_text ? TEXT_WIDTH : max_text, &text_w, &text_h);
    f32 button_h = uitext_line_height() + 2.0f * LABEL_TOP_PAD;
    f32 row_w = 0.0f, biggest = 0.0f;
    f32 widths[MSGBOX_BUTTONS];
    for (int i = 0; i < count; i++) {
        widths[i] = uitext_width(msgbox_button(i)) + 2.0f * LABEL_LEFT_PAD;
        row_w += (i ? BUTTON_LEFT_PAD : 0.0f) + widths[i];
        if (widths[i] > biggest)
            biggest = widths[i];
    }
    bool row = row_w < text_w;
    /* The room between the safe area's top and the hint bar (menu.c's:
     * a line and 8 high, at the bottom of the safe area). */
    f32 bottom = UI_HEIGHT - UI_SAFE_Y - (uitext_line_height() + 8.0f) - BORDER - BUTTON_GAP;
    f32 fixed = TEXT_PAD + text_h + TEXT_BUTTON_PAD + BUTTON_MAIN_PAD;
    /* One under another, as OpenMW: in columns when they'd be taller than
     * the room (OpenMW's screens are taller than the Wii's 480 lines). */
    int rows = count;
    f32 room = bottom - (UI_SAFE_Y + BORDER) - fixed;
    if (!row && rows > 1 && (f32)rows * (button_h + BUTTON_TOP_PAD) - BUTTON_TOP_PAD > room) {
        rows = (int)((room + BUTTON_TOP_PAD) / (button_h + BUTTON_TOP_PAD));
        if (rows < 1)
            rows = 1;
    }
    int columns = row ? 1 : (count + rows - 1) / rows;
    if (row)
        rows = 1;
    f32 grid_w = (f32)columns * biggest + (f32)(columns - 1) * BUTTON_LEFT_PAD;
    f32 w, h;
    if (row) {
        w = text_w + 3.0f * TEXT_PAD;
    } else {
        f32 inner = text_w > grid_w ? text_w : grid_w;
        w = inner + 3.0f * TEXT_PAD;
    }
    h = fixed + (f32)rows * button_h + (f32)(rows - 1) * BUTTON_TOP_PAD;
    f32 x = (UI_WIDTH - w) * 0.5f, y = (UI_HEIGHT - h) * 0.5f;
    if (y + h > bottom)
        y = bottom - h;
    if (y < UI_SAFE_Y + BORDER)
        y = UI_SAFE_Y + BORDER;
    l->box = (UiRect){ x, y, w, h };
    l->text = (UiRect){ x + (w - text_w) * 0.5f, y + TEXT_PAD, text_w, text_h };
    f32 top = y + TEXT_PAD + text_h + TEXT_BUTTON_PAD;
    f32 left = x + (w - row_w) * 0.5f;
    f32 grid_left = x + (w - grid_w) * 0.5f;
    for (int i = 0; i < count; i++) {
        if (row) {
            l->buttons[i] = (UiRect){ left, top, widths[i], button_h };
            left += widths[i] + BUTTON_LEFT_PAD;
        } else { /* down each column, then the next: the D-pad's order */
            int c = i / rows, r = i % rows;
            l->buttons[i] =
                (UiRect){ grid_left + (f32)c * (biggest + BUTTON_LEFT_PAD),
                          top + (f32)r * (button_h + BUTTON_TOP_PAD), biggest, button_h };
        }
    }
}

void msgboxview_update(void)
{
    if (msgbox_is_open()) {
        lay_out(&s_layout);
        f32 px, py;
        if (menu_pointer(&px, &py)) {
            int at = focus_at(s_layout.buttons, s_layout.count, px, py);
            if (at >= 0)
                msgbox_set_focus(at);
        }
        if (menu_repeat(ACTION_UI_UP) || menu_repeat(ACTION_UI_LEFT))
            msgbox_move(-1);
        if (menu_repeat(ACTION_UI_DOWN) || menu_repeat(ACTION_UI_RIGHT))
            msgbox_move(1);
        if (input_pressed(ACTION_ACTIVATE))
            msgbox_choose();
        else if (input_pressed(ACTION_BACK))
            msgbox_back();
        input_consume(); /* the game doesn't see it */
    }
    msgbox_frame();
}

void msgboxview_draw(void)
{
    if (!msgbox_is_open())
        return;
    Layout *l = &s_layout;
    lay_out(l);
    uitext_panel(l->box.x - BORDER, l->box.y - BORDER, l->box.w + 2.0f * BORDER,
                 l->box.h + 2.0f * BORDER);
    uitext_draw(l->text.x, l->text.y, l->text.w + 1.0f, k_ui_normal, msgbox_text());
    for (int i = 0; i < l->count; i++) {
        const UiRect *r = &l->buttons[i];
        bool focused = i == msgbox_focus();
        if (focused)
            menu_draw_focus(r->x, r->y, r->w, r->h);
        else
            draw2d_rect_outline(r->x, r->y, r->w, r->h, 1.0f, k_ui_border);
        uitext_draw(r->x + LABEL_LEFT_PAD, r->y + LABEL_TOP_PAD, -1.0f,
                    focused ? k_ui_over : k_ui_normal, msgbox_button(i));
    }
    static const MenuHint hints[] = {
        { ACTION_ACTIVATE, "Choose" },
        { ACTION_COUNT, NULL },
    };
    menu_draw_hints(hints);
}

const char *msgboxview_focus_text(void)
{
    if (!msgbox_is_open())
        s_focus_text[0] = '\0';
    else
        snprintf(s_focus_text, sizeof s_focus_text, "Message box: %.80s",
                 msgbox_button(msgbox_focus()));
    return s_focus_text;
}

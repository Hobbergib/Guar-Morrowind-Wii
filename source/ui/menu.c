#include <math.h>
#include <ogc/lwp_watchdog.h>
#include <stdio.h>
#include <string.h>

#include "gfx/draw2d.h"
#include "ui/buttonicon.h"
#include "ui/focus.h"
#include "ui/inputtest.h"
#include "ui/menu.h"
#include "ui/optionsmenu.h"
#include "ui/uiskin.h"
#include "ui/uitext.h"

#define REPEAT_DELAY_MS    400 /* holding a direction repeats after this... */
#define REPEAT_INTERVAL_MS 100 /* ...this often */
#define BUTTON_WIDTH       260.0f
#define BUTTON_PAD         10.0f /* above and below a button's text */
#define BUTTON_GAP         8.0f
#define MAX_ITEMS          (5 + MENU_MAX_PAGES)

typedef enum Screen { SCREEN_CLOSED, SCREEN_MAIN, SCREEN_OPTIONS, SCREEN_INPUTTEST } Screen;

typedef enum ItemKind {
    ITEM_RETURN,
    ITEM_OPTIONS,
    ITEM_CONSOLE,
    ITEM_PAGE,
    ITEM_INPUTTEST,
    ITEM_EXIT
} ItemKind;

typedef struct Item {
    ItemKind kind;
    const char *label;
    int page;
} Item;

static Screen s_screen;
static Item s_items[MAX_ITEMS];
static int s_count;
static int s_focus;
static const char *s_page_names[MENU_MAX_PAGES];
static int s_page_numbers[MENU_MAX_PAGES];
static int s_pages;
static char s_focus_text[128];

/* The pointer: where it was, and whether it's in use. */
static bool s_pointer_active;
static f32 s_pointer_x, s_pointer_y;
static bool s_pointer_seen;

/* Repeating held directions. */
static u64 s_held_since[ACTION_COUNT];
static u64 s_last_repeat[ACTION_COUNT];

void menu_set_pages(const char *const *names, const int *numbers, int count)
{
    s_pages = count < MENU_MAX_PAGES ? count : MENU_MAX_PAGES;
    for (int i = 0; i < s_pages; i++) {
        s_page_names[i] = names[i];
        s_page_numbers[i] = numbers[i];
    }
}

void menu_open(void)
{
    s_count = 0;
    s_items[s_count++] = (Item){ ITEM_RETURN, "Return", 0 };
    s_items[s_count++] = (Item){ ITEM_OPTIONS, "Options", 0 };
    s_items[s_count++] = (Item){ ITEM_CONSOLE, "Console", 0 };
    for (int i = 0; i < s_pages; i++)
        s_items[s_count++] = (Item){ ITEM_PAGE, s_page_names[i], s_page_numbers[i] };
    s_items[s_count++] = (Item){ ITEM_INPUTTEST, "Input test", 0 };
    s_items[s_count++] = (Item){ ITEM_EXIT, "Exit", 0 };
    s_focus = 0;
    s_screen = SCREEN_MAIN;
    memset(s_held_since, 0, sizeof s_held_since);
    s_pointer_active = false;
    s_pointer_seen = false;
}

void menu_open_inputtest(void)
{
    menu_open();
    while (s_items[s_focus].kind != ITEM_INPUTTEST)
        s_focus++; /* where the main menu is, back from it */
    inputtest_open();
    s_screen = SCREEN_INPUTTEST;
}

void menu_close(void)
{
    s_screen = SCREEN_CLOSED;
}

bool menu_is_open(void)
{
    return s_screen != SCREEN_CLOSED;
}

bool menu_repeat(InputAction action)
{
    u64 now = gettime();
    if (input_pressed(action)) {
        s_held_since[action] = now;
        s_last_repeat[action] = now;
        return true;
    }
    if (!input_held(action) || s_held_since[action] == 0) {
        s_held_since[action] = 0;
        return false;
    }
    if (ticks_to_millisecs(now - s_held_since[action]) < REPEAT_DELAY_MS ||
        ticks_to_millisecs(now - s_last_repeat[action]) < REPEAT_INTERVAL_MS)
        return false;
    s_last_repeat[action] = now;
    return true;
}

#define POINTER_MOVE 8.0f /* pixels from where it rested that count as moving it */

bool menu_pointer(float *x, float *y)
{
    InputPointer ptr = input_pointer();
    if (!ptr.valid || !ptr.on_screen) {
        s_pointer_seen = false;
        s_pointer_active = false;
        return false;
    }
    if (!s_pointer_seen || input_pressed(ACTION_UI_UP) || input_pressed(ACTION_UI_DOWN) ||
        input_pressed(ACTION_UI_LEFT) || input_pressed(ACTION_UI_RIGHT)) {
        /* Where it rests now; only moving away from here takes focus. */
        s_pointer_active = false;
        s_pointer_x = ptr.x;
        s_pointer_y = ptr.y;
    }
    s_pointer_seen = true;
    if (fabsf(ptr.x - s_pointer_x) > POINTER_MOVE || fabsf(ptr.y - s_pointer_y) > POINTER_MOVE)
        s_pointer_active = true;
    *x = ptr.x;
    *y = ptr.y;
    return s_pointer_active;
}

/* The hint bar's height (menu_draw_hints): a line inside its border. */
#define HINT_INSET UISKIN_BORDER
f32 menu_hints_height(void)
{
    return uitext_line_height() + 2.0f * HINT_INSET;
}

#define ROOM_GAP 8.0f /* between a menu's window and the hint bar */
f32 menu_room_bottom(void)
{
    return UI_HEIGHT - UI_SAFE_Y - menu_hints_height() - ROOM_GAP;
}

/* The main menu's buttons: a column in the middle of the space above the
 * hint bar, as wide as the widest label needs (at least BUTTON_WIDTH). With
 * a tall font and many items the padding shrinks so the panel fits. */
#define PANEL_MARGIN 16.0f
static void layout(UiRect *rects)
{
    f32 widest = BUTTON_WIDTH;
    for (int i = 0; i < s_count; i++)
        widest = fmaxf(widest, uitext_width(s_items[i].label) + 4.0f * BUTTON_PAD);
    f32 top = UI_SAFE_Y, bottom = menu_room_bottom();
    f32 room = bottom - top - 2.0f * PANEL_MARGIN - (f32)(s_count - 1) * BUTTON_GAP;
    f32 pad = fmaxf(3.0f, fminf(BUTTON_PAD, (room / (f32)s_count - uitext_line_height()) * 0.5f));
    f32 h = uitext_line_height() + 2.0f * pad;
    f32 total = (f32)s_count * h + (f32)(s_count - 1) * BUTTON_GAP;
    f32 x = floorf((UI_WIDTH - widest) * 0.5f), y = floorf((top + bottom - total) * 0.5f);
    for (int i = 0; i < s_count; i++)
        rects[i] = (UiRect){ x, y + (f32)i * (h + BUTTON_GAP), widest, h };
}

static MenuEvent update_main(int *page)
{
    UiRect rects[MAX_ITEMS];
    layout(rects);
    f32 px, py;
    if (menu_pointer(&px, &py)) {
        int at = focus_at(rects, s_count, px, py);
        if (at >= 0)
            s_focus = at;
    }
    if (menu_repeat(ACTION_UI_DOWN))
        s_focus = focus_move(rects, s_count, s_focus, 0, 1, true);
    if (menu_repeat(ACTION_UI_UP))
        s_focus = focus_move(rects, s_count, s_focus, 0, -1, true);
    if (input_pressed(ACTION_BACK) || input_pressed(ACTION_MENU)) {
        menu_close();
        return MENU_EVENT_NONE;
    }
    if (!input_pressed(ACTION_ACTIVATE))
        return MENU_EVENT_NONE;
    const Item *item = &s_items[s_focus];
    switch (item->kind) {
    case ITEM_RETURN: menu_close(); return MENU_EVENT_NONE;
    case ITEM_OPTIONS:
        optionsmenu_open();
        s_screen = SCREEN_OPTIONS;
        return MENU_EVENT_NONE;
    case ITEM_INPUTTEST:
        inputtest_open();
        s_screen = SCREEN_INPUTTEST;
        return MENU_EVENT_NONE;
    case ITEM_CONSOLE: menu_close(); return MENU_EVENT_CONSOLE;
    case ITEM_PAGE:
        menu_close();
        *page = item->page;
        return MENU_EVENT_PAGE;
    case ITEM_EXIT: return MENU_EVENT_EXIT;
    }
    return MENU_EVENT_NONE;
}

MenuEvent menu_update(int *page)
{
    switch (s_screen) {
    case SCREEN_MAIN: return update_main(page);
    case SCREEN_OPTIONS:
        if (!optionsmenu_update())
            s_screen = SCREEN_MAIN;
        return MENU_EVENT_NONE;
    case SCREEN_INPUTTEST:
        if (!inputtest_update())
            s_screen = SCREEN_MAIN;
        return MENU_EVENT_NONE;
    default: return MENU_EVENT_NONE;
    }
}

void menu_draw_focus(float x, float y, float w, float h)
{
    draw2d_rect(x, y, w, h, uitext_color(UI_FOCUS));
    uiskin_button(x, y, w, h);
}

/* One hint: the button's icon (or its name, for combos) and what it does.
 * Returns its width; draws it only with draw. */
static f32 hint(f32 x, f32 y, f32 icon_h, InputDevice device, const MenuHint *h, bool draw)
{
    const f32 gap = 6.0f;
    f32 w;
    if (buttonicon_has(device, h->action)) {
        w = draw ? buttonicon_draw(x, y + HINT_INSET + 1.0f, icon_h, device, h->action)
                 : buttonicon_width(device, h->action, icon_h);
        if (!h->what[0])
            return w + 3.0f; /* an icon that shares the next one's words */
        if (draw)
            uitext_draw(x + w + gap, y + HINT_INSET, -1.0f, uitext_color(UI_NORMAL), h->what);
        return w + gap + uitext_width(h->what);
    }
    char text[64];
    snprintf(text, sizeof text, "%s: %s", input_button_name(device, h->action), h->what);
    if (draw)
        uitext_draw(x, y + HINT_INSET, -1.0f, uitext_color(UI_NORMAL), text);
    return uitext_width(text);
}

void menu_draw_hints(const MenuHint *hints)
{
    const f32 spacing = 24.0f;
    InputDevice device = input_last_device();
    /* Icons sit inside the bar's border, a pixel clear of it, all one
     * height: the text's line less two. */
    f32 h = menu_hints_height(), icon_h = floorf(uitext_line_height()) - 2.0f;
    f32 left = draw2d_left(), right = draw2d_right();
    f32 y = UI_HEIGHT - UI_SAFE_Y - h;
    uiskin_window(left - UISKIN_BORDER, y, right - left + 2.0f * UISKIN_BORDER, h);

    /* Measure, then draw centered. */
    f32 x = 0.0f;
    for (int pass = 0; pass < 2; pass++) {
        bool draw = pass == 1;
        if (draw)
            x = (left + right) * 0.5f - x * 0.5f; /* x was the total width */
        bool spaced = false; /* no space before the first, nor after an icon sharing words */
        for (const MenuHint *m = hints; m->action != ACTION_COUNT; m++) {
            if (!input_button_name(device, m->action)[0])
                continue; /* not on this controller */
            x += spaced ? spacing : 0.0f;
            x += hint(x, y, icon_h, device, m, draw);
            spaced = m->what[0] != '\0';
        }
    }
}

static void draw_main(void)
{
    UiRect rects[MAX_ITEMS];
    layout(rects);
    const f32 margin = PANEL_MARGIN;
    f32 top = rects[0].y - margin, bottom = rects[s_count - 1].y + rects[s_count - 1].h + margin;
    uitext_panel(rects[0].x - margin, top, rects[0].w + 2.0f * margin, bottom - top);
    for (int i = 0; i < s_count; i++) {
        const UiRect *r = &rects[i];
        if (i == s_focus)
            menu_draw_focus(r->x, r->y, r->w, r->h);
        else
            uiskin_button(r->x, r->y, r->w, r->h);
        uitext_draw_centered(r->x + r->w * 0.5f, r->y + (r->h - uitext_line_height()) * 0.5f,
                             i == s_focus ? uitext_color(UI_OVER) : uitext_color(UI_NORMAL),
                             s_items[i].label);
    }
    static const MenuHint hints[] = {
        { ACTION_ACTIVATE, "Select" },
        { ACTION_BACK, "Return" },
        { ACTION_COUNT, NULL },
    };
    menu_draw_hints(hints);
}

void menu_draw(void)
{
    if (s_screen == SCREEN_CLOSED)
        return;
    f32 left = draw2d_left(), right = draw2d_right();
    draw2d_rect(left, 0.0f, right - left, UI_HEIGHT, (GXColor){ 0, 0, 0, 96 });
    if (s_screen == SCREEN_MAIN)
        draw_main();
    else if (s_screen == SCREEN_OPTIONS)
        optionsmenu_draw();
    else
        inputtest_draw();
}

const char *menu_focus_text(void)
{
    switch (s_screen) {
    case SCREEN_MAIN:
        snprintf(s_focus_text, sizeof s_focus_text, "Main menu: %s", s_items[s_focus].label);
        break;
    case SCREEN_OPTIONS: optionsmenu_focus_text(s_focus_text, sizeof s_focus_text); break;
    case SCREEN_INPUTTEST: inputtest_focus_text(s_focus_text, sizeof s_focus_text); break;
    default: s_focus_text[0] = '\0'; break;
    }
    return s_focus_text;
}

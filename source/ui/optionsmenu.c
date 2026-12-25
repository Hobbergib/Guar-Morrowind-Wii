#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/gamedata.h"
#include "core/settings.h"
#include "gfx/draw2d.h"
#include "input/input.h"
#include "ui/focus.h"
#include "ui/menu.h"
#include "ui/optionsmenu.h"
#include "ui/uiskin.h"
#include "ui/uitext.h"

typedef enum Tab {
    TAB_GRAPHICS,
    TAB_GAMEPLAY,
    TAB_AUDIO,
    TAB_CONTROLS,
    TAB_DEBUG,
    TAB_CONTENT,
    TAB_COUNT
} Tab;

static const char *const k_tab_names[TAB_COUNT] = { "Graphics", "Gameplay", "Audio",
                                                    "Controls", "Debug",    "Content" };

/* Where each setting goes and what it's called; a key ending in '.' is a
 * whole category. The first match wins; anything else is Debug, named
 * after its key. */
typedef struct Placement {
    const char *key;
    Tab tab;
    const char *label; /* NULL: from the key */
} Placement;

static const Placement k_places[] = {
    { "view.distance", TAB_GRAPHICS, "View distance" },
    { "view.short_distance", TAB_GRAPHICS, "View distance in heavy places" },
    { "view.heavy_triangles", TAB_GRAPHICS, "Heavy places: triangles" },
    { "video.world_fps", TAB_GRAPHICS, "Frame rate in the world" },
    { "video.fallback_30", TAB_GRAPHICS, "Drop to 30 when slow" },
    { "video.width", TAB_GRAPHICS, "Picture width" },
    { "render.point_lights", TAB_GRAPHICS, "Light from lamps and fires" },
    { "render.max_point_lights", TAB_GRAPHICS, "Lights per object" },
    { "ui.font", TAB_GRAPHICS, "Menu font" },
    { "ui.transparency", TAB_GRAPHICS, "Menu transparency" },
    { "input.always_run", TAB_GAMEPLAY, "Always run" },
    { "game.start", TAB_GAMEPLAY, "Start in" },
    { "camera.head_bobbing", TAB_GAMEPLAY, "Head bobbing" },
    { "camera.head_bobbing_step", TAB_GAMEPLAY, "Head bobbing: step" },
    { "camera.head_bobbing_height", TAB_GAMEPLAY, "Head bobbing: height" },
    { "camera.head_bobbing_roll", TAB_GAMEPLAY, "Head bobbing: roll" },
    { "music.enabled", TAB_AUDIO, "Music" },
    { "music.volume", TAB_AUDIO, "Music volume" },
    { "input.stick_deadzone", TAB_CONTROLS, "Stick dead zone" },
    { "input.motion_attacks", TAB_CONTROLS, "Swing the Wii Remote to attack" },
    { "pointer.", TAB_CONTROLS, NULL },
    { "look.box", TAB_CONTROLS, "Pointer: middle that doesn't turn" },
    { "swing.", TAB_CONTROLS, NULL },
    { "keyboard.", TAB_CONTROLS, NULL },
    { "debug.overlay", TAB_DEBUG, "Debug overlay" },
    { "log.level", TAB_DEBUG, "Log detail" },
};

#define MAX_ROWS     (SETTINGS_MAX > 32 ? SETTINGS_MAX : 32)
#define CONTENT_SIZE 2048
#define PANEL_X      MENU_WINDOW_X
#define PANEL_W      MENU_WINDOW_W
#define PANEL_TOP    MENU_WINDOW_TOP
#define ROW_PAD      MENU_ROW_PAD
#define SCROLL_W     8.0f /* the scroll bar, right of the rows when they don't all fit */
#define INFO_LINES   4

static Tab s_tab;
static int s_rows[MAX_ROWS]; /* settings by index, or content lines */
static int s_row_count;
static int s_focus;
static int s_scroll;
static bool s_dirty;
static char s_content[CONTENT_SIZE]; /* the pack's info, a line a row */
static const char *s_content_lines[MAX_ROWS];
static int s_content_count;

static const Placement *placement(const char *key)
{
    for (size_t i = 0; i < sizeof k_places / sizeof k_places[0]; i++) {
        const char *k = k_places[i].key;
        size_t len = strlen(k);
        if (k[len - 1] == '.' ? strncmp(key, k, len) == 0 : strcmp(key, k) == 0)
            return &k_places[i];
    }
    return NULL;
}

/* Where a setting comes in its tab: the table's order, then the
 * registry's. */
static int rank_of(int index)
{
    const Placement *p = placement(settings_at(index)->key);
    int place = p ? (int)(p - k_places) : (int)(sizeof k_places / sizeof k_places[0]);
    return place * SETTINGS_MAX + index;
}

static Tab tab_of(const Setting *s)
{
    const Placement *p = placement(s->key);
    return p ? p->tab : TAB_DEBUG;
}

/* "swing.start_g" -> "Swing start g". */
static void label_of(const Setting *s, char *buf, size_t size)
{
    const Placement *p = placement(s->key);
    if (p && p->label) {
        snprintf(buf, size, "%s", p->label);
        return;
    }
    snprintf(buf, size, "%s", s->key);
    for (char *c = buf; *c; c++)
        if (*c == '.' || *c == '_')
            *c = ' ';
    buf[0] = (char)toupper((unsigned char)buf[0]);
}

/* What built the pack: the profile and files from pack/info.txt. */
static void load_content(void)
{
    s_content_count = 0;
    size_t size = 0;
    char *text = gamedata_load_text("pack/info.txt", &size);
    if (!text) {
        snprintf(s_content, sizeof s_content, "No pack: loose files from guar/data");
        s_content_lines[s_content_count++] = s_content;
        return;
    }
    snprintf(s_content, sizeof s_content, "%s", text);
    free(text);
    for (char *line = strtok(s_content, "\n"); line && s_content_count < MAX_ROWS;
         line = strtok(NULL, "\n")) {
        if (strncmp(line, "built:", 6) == 0 || strncmp(line, "converter:", 10) == 0 ||
            strncmp(line, "profile:", 8) == 0 || strncmp(line, "content:", 8) == 0 ||
            strncmp(line, "archive:", 8) == 0 || strncmp(line, "data:", 5) == 0)
            s_content_lines[s_content_count++] = line;
    }
}

static void fill_tab(void)
{
    s_row_count = 0;
    if (s_tab == TAB_CONTENT) {
        for (int i = 0; i < s_content_count; i++)
            s_rows[s_row_count++] = i;
    } else {
        for (int i = 0; i < settings_count() && s_row_count < MAX_ROWS; i++) {
            if (tab_of(settings_at(i)) != s_tab)
                continue;
            int at = s_row_count++; /* insertion sort by rank */
            while (at > 0 && rank_of(s_rows[at - 1]) > rank_of(i)) {
                s_rows[at] = s_rows[at - 1];
                at--;
            }
            s_rows[at] = i;
        }
    }
    s_focus = 0;
    s_scroll = 0;
}

void optionsmenu_open(void)
{
    s_tab = TAB_GRAPHICS;
    s_dirty = false;
    load_content();
    fill_tab();
}

static const Setting *focused_setting(void)
{
    if (s_tab == TAB_CONTENT || s_focus >= s_row_count)
        return NULL;
    return settings_at(s_rows[s_focus]);
}

/* Layout: the title, the tabs, the rows, then the info panel. */
static f32 row_height(void)
{
    return uitext_line_height() + 2.0f * ROW_PAD;
}

static f32 tabs_y(void)
{
    return PANEL_TOP + uitext_line_height() + 16.0f;
}

static f32 rows_y(void)
{
    return tabs_y() + row_height() + 12.0f;
}

static f32 panel_bottom(void)
{
    return menu_room_bottom();
}

static f32 info_y(void)
{
    return panel_bottom() - (f32)INFO_LINES * uitext_line_height() - 16.0f;
}

static int visible_rows(void)
{
    int n = (int)((info_y() - 8.0f - rows_y()) / row_height());
    return n > 1 ? n : 1;
}

/* The tabs, each as wide as its name and a pad: all of them when they fit across,
 * else as many as fit around the current one (the others get no width). */
static void tab_rects(UiRect *rects)
{
    /* 16 around each name, or as little as 12 when that lets them all fit (less runs names
     * together). */
    const f32 room = PANEL_W - 48.0f;
    f32 names = 0.0f, widths[TAB_COUNT];
    for (int i = 0; i < TAB_COUNT; i++)
        names += uitext_width(k_tab_names[i]);
    f32 pad = fminf(16.0f, fmaxf(12.0f, floorf((room - names) / (f32)TAB_COUNT)));
    for (int i = 0; i < TAB_COUNT; i++)
        widths[i] = uitext_width(k_tab_names[i]) + pad;
    int first = (int)s_tab, last = (int)s_tab;
    f32 used = widths[s_tab];
    for (bool grew = true; grew;) {
        grew = false;
        if (last + 1 < TAB_COUNT && used + widths[last + 1] <= room) {
            used += widths[++last];
            grew = true;
        }
        if (first > 0 && used + widths[first - 1] <= room) {
            used += widths[--first];
            grew = true;
        }
    }
    f32 x = UI_WIDTH * 0.5f - used * 0.5f;
    for (int i = 0; i < TAB_COUNT; i++) {
        bool shown = i >= first && i <= last;
        rects[i] = (UiRect){ x, tabs_y(), shown ? widths[i] : 0.0f, row_height() };
        if (shown)
            x += widths[i];
    }
}

static bool scrolls(void)
{
    return s_row_count > visible_rows();
}

static int row_rects(UiRect *rects)
{
    int n = 0;
    f32 w = PANEL_W - 16.0f - (scrolls() ? SCROLL_W + 6.0f : 0.0f);
    for (int i = s_scroll; i < s_row_count && n < visible_rows(); i++, n++)
        rects[n] = (UiRect){ PANEL_X + 8.0f, rows_y() + (f32)n * row_height(), w, row_height() };
    return n;
}

/* A scroll bar right of the rows (OpenMW's lists have one): a thin box
 * the rows' height, and a bar in it for the part shown. */
static void draw_scroll_bar(void)
{
    if (!scrolls())
        return;
    f32 x = PANEL_X + PANEL_W - 8.0f - SCROLL_W, y = rows_y();
    f32 h = (f32)visible_rows() * row_height();
    uiskin_box(x, y, SCROLL_W, h);
    f32 inner = h - 4.0f;
    f32 bar_h = fmaxf(6.0f, inner * (f32)visible_rows() / (f32)s_row_count);
    f32 bar_y = y + 2.0f + (inner - bar_h) * (f32)s_scroll / (f32)(s_row_count - visible_rows());
    draw2d_rect(x + 2.0f, floorf(bar_y), SCROLL_W - 4.0f, floorf(bar_h), uitext_color(UI_NORMAL));
}

static void keep_focus_visible(void)
{
    if (s_focus < s_scroll)
        s_scroll = s_focus;
    if (s_focus >= s_scroll + visible_rows())
        s_scroll = s_focus - visible_rows() + 1;
}

static void switch_tab(int tab)
{
    s_tab = (Tab)((tab + TAB_COUNT) % TAB_COUNT);
    fill_tab();
}

bool optionsmenu_update(void)
{
    if (input_pressed(ACTION_BACK) || input_pressed(ACTION_MENU)) {
        if (s_dirty)
            settings_changed(); /* saves settings.cfg */
        s_dirty = false;
        return false;
    }
    if (input_pressed(ACTION_TAB_NEXT))
        switch_tab((int)s_tab + 1);
    if (input_pressed(ACTION_TAB_PREV))
        switch_tab((int)s_tab - 1);

    f32 px, py;
    bool pointing_at_tab = false;
    if (menu_pointer(&px, &py)) {
        UiRect rects[MAX_ROWS];
        int n = row_rects(rects);
        int at = focus_at(rects, n, px, py);
        if (at >= 0)
            s_focus = s_scroll + at;
        UiRect tabs[TAB_COUNT];
        tab_rects(tabs);
        int tab = focus_at(tabs, TAB_COUNT, px, py);
        if (tab >= 0 && input_pressed(ACTION_ACTIVATE)) {
            if (tab != (int)s_tab)
                switch_tab(tab);
            pointing_at_tab = true;
        }
    }
    if (s_row_count > 0) {
        if (menu_repeat(ACTION_UI_DOWN))
            s_focus = (s_focus + 1) % s_row_count;
        if (menu_repeat(ACTION_UI_UP))
            s_focus = (s_focus + s_row_count - 1) % s_row_count;
    }
    keep_focus_visible();

    const Setting *s = focused_setting();
    if (s) {
        int step = menu_repeat(ACTION_UI_RIGHT) - menu_repeat(ACTION_UI_LEFT);
        if (step && settings_step(s, step))
            s_dirty = true;
        if (s->type == SETTING_BOOL && input_pressed(ACTION_ACTIVATE) && !pointing_at_tab) {
            settings_step(s, 1);
            s_dirty = true;
        }
        if (input_pressed(ACTION_JUMP) && !settings_is_default(s)) {
            settings_reset(s);
            s_dirty = true;
        }
    }
    return true;
}

/* A value as the menu shows it: On or Off, or a number with no more
 * decimals than it needs (6144, 0.85, 0.5). */
static void format_number(const Setting *s, float v, char *buf, size_t size)
{
    if (s->type == SETTING_BOOL) {
        snprintf(buf, size, "%s", v != 0.0f ? "On" : "Off");
        return;
    }
    if (s->names) {
        snprintf(buf, size, "%s", settings_choice_label(s, (int)v));
        return;
    }
    if (s->type == SETTING_INT) {
        snprintf(buf, size, "%d", (int)v);
        return;
    }
    snprintf(buf, size, "%.2f", (double)v);
    char *dot = strchr(buf, '.');
    if (!dot)
        return;
    char *end = buf + strlen(buf);
    while (end > dot + 1 && end[-1] == '0')
        *--end = '\0';
    if (end == dot + 1)
        *dot = '\0';
}

static float value_of(const Setting *s)
{
    switch (s->type) {
    case SETTING_BOOL: return *(bool *)s->value ? 1.0f : 0.0f;
    case SETTING_INT: return (float)*(int *)s->value;
    default: return *(float *)s->value;
    }
}

static void format_value(const Setting *s, char *buf, size_t size)
{
    format_number(s, value_of(s), buf, size);
}

static void draw_info(void)
{
    f32 x = PANEL_X + 16.0f, y = info_y(), w = PANEL_W - 32.0f;
    uiskin_divider(PANEL_X + 8.0f, y - 8.0f, PANEL_W - 16.0f);
    const Setting *s = focused_setting();
    if (!s) {
        uitext_draw(x, y, w, uitext_color(UI_DISABLED),
                    s_tab == TAB_CONTENT
                        ? "What built this pack. Change it with the converter on your PC."
                        : "");
        return;
    }
    char help[160];
    snprintf(help, sizeof help, "%s", s->help); /* the console's line, as a sentence */
    help[0] = (char)toupper((unsigned char)help[0]);
    f32 used = uitext_draw(x, y, w, uitext_color(UI_NORMAL), help);
    char def[32], line[192];
    format_number(s, s->default_value, def, sizeof def);
    if (s->type == SETTING_BOOL || s->names) {
        snprintf(line, sizeof line, "Default %s", def);
    } else {
        char lo[32], hi[32], step[32];
        format_number(s, s->min, lo, sizeof lo);
        format_number(s, s->max, hi, sizeof hi);
        format_number(s, settings_step_size(s), step, sizeof step);
        snprintf(line, sizeof line, "Default %s, from %s to %s by %s", def, lo, hi, step);
    }
    uitext_draw(x, y + used, w, uitext_color(UI_DISABLED), line);
}

void optionsmenu_draw(void)
{
    uitext_panel(PANEL_X, PANEL_TOP, PANEL_W, panel_bottom() - PANEL_TOP);
    uiskin_caption(PANEL_X + UISKIN_BORDER, PANEL_TOP + UISKIN_BORDER,
                   PANEL_W - 2.0f * UISKIN_BORDER, "Options");

    UiRect tabs[TAB_COUNT];
    tab_rects(tabs);
    for (int i = 0; i < TAB_COUNT; i++) {
        const UiRect *r = &tabs[i];
        bool on = i == (int)s_tab;
        if (r->w <= 0.0f)
            continue;
        if (on)
            menu_draw_focus(r->x, r->y, r->w, r->h);
        uitext_draw_centered(r->x + r->w * 0.5f, r->y + ROW_PAD,
                             on ? uitext_color(UI_OVER) : uitext_color(UI_NORMAL), k_tab_names[i]);
    }

    if (tabs[0].w <= 0.0f)
        uitext_draw(PANEL_X + 12.0f, tabs_y() + ROW_PAD, -1.0f, uitext_color(UI_DISABLED), "<");
    if (tabs[TAB_COUNT - 1].w <= 0.0f)
        uitext_draw_right(PANEL_X + PANEL_W - 12.0f, tabs_y() + ROW_PAD, uitext_color(UI_DISABLED),
                          ">");

    UiRect rects[MAX_ROWS];
    int n = row_rects(rects);
    for (int i = 0; i < n; i++) {
        int row = s_scroll + i;
        const UiRect *r = &rects[i];
        bool focused = row == s_focus;
        if (focused)
            menu_draw_focus(r->x, r->y, r->w, r->h);
        GXColor color = focused ? uitext_color(UI_OVER) : uitext_color(UI_NORMAL);
        if (s_tab == TAB_CONTENT) {
            uitext_draw(r->x + 8.0f, r->y + ROW_PAD, -1.0f, color, s_content_lines[s_rows[row]]);
            continue;
        }
        const Setting *s = settings_at(s_rows[row]);
        char label[64], value[40], shown[48];
        label_of(s, label, sizeof label);
        format_value(s, value, sizeof value);
        if (focused && s->type != SETTING_BOOL)
            snprintf(shown, sizeof shown, "< %s >", value);
        else
            snprintf(shown, sizeof shown, "%s", value);
        uitext_draw(r->x + 8.0f, r->y + ROW_PAD, -1.0f, color, label);
        uitext_draw_right(r->x + r->w - 8.0f, r->y + ROW_PAD,
                          settings_is_default(s) ? color : uitext_color(UI_PRESSED), shown);
    }
    draw_scroll_bar();
    draw_info();

    const Setting *s = focused_setting();
    static const MenuHint k_setting_hints[] = {
        { ACTION_UI_LEFT, "Less" }, { ACTION_UI_RIGHT, "More" }, { ACTION_JUMP, "Default" },
        { ACTION_TAB_PREV, "" },    { ACTION_TAB_NEXT, "Tab" },  { ACTION_BACK, "Back" },
        { ACTION_COUNT, NULL },
    };
    static const MenuHint k_bool_hints[] = {
        { ACTION_ACTIVATE, "On/off" }, { ACTION_JUMP, "Default" }, { ACTION_TAB_PREV, "" },
        { ACTION_TAB_NEXT, "Tab" },    { ACTION_BACK, "Back" },    { ACTION_COUNT, NULL },
    };
    static const MenuHint k_content_hints[] = {
        { ACTION_TAB_PREV, "" },
        { ACTION_TAB_NEXT, "Tab" },
        { ACTION_BACK, "Back" },
        { ACTION_COUNT, NULL },
    };
    menu_draw_hints(!s                        ? k_content_hints
                    : s->type == SETTING_BOOL ? k_bool_hints
                                              : k_setting_hints);
}

void optionsmenu_focus_text(char *buf, size_t size)
{
    const Setting *s = focused_setting();
    char label[64] = "";
    if (s)
        label_of(s, label, sizeof label);
    else if (s_tab == TAB_CONTENT && s_focus < s_row_count)
        snprintf(label, sizeof label, "%s", s_content_lines[s_rows[s_focus]]);
    snprintf(buf, size, "Options, %s: %s", k_tab_names[s_tab], label);
}

#include <ctype.h>
#include <math.h>
#include <stdio.h>

#include "gfx/draw2d.h"
#include "input/input.h"
#include "input/keyboard.h"
#include "ui/buttonicon.h"
#include "ui/inputtest.h"
#include "ui/menu.h"
#include "ui/uiskin.h"
#include "ui/uitext.h"

#define MARGIN        8.0f /* from the window's edge to the rows, as Options' */
#define HALVES_GAP    16.0f
#define STICK_ROWS    5 /* the sticks' boxes are as tall as this many rows */
#define DOT           10.0f
#define INFO_LINES    4
#define COLUMN        100.0f /* the motion's numbers, one below the other */
#define ATTACK_FRAMES 30     /* the last attack is framed for so long */
#define MOTION_FRAMES 60     /* the strongest motion stays for so long */

/* What the buttons do, a row each: the D-pad's directions share one. */
static const struct {
    InputAction action;
    const char *name;
} k_rows[] = {
    { ACTION_ACTIVATE, "Activate" },
    { ACTION_BACK, "Back" },
    { ACTION_JUMP, "Jump" },
    { ACTION_ATTACK, "Attack" },
    { ACTION_JOURNAL, "Journal" },
    { ACTION_TAB_PREV, "Previous tab" },
    { ACTION_TAB_NEXT, "Next tab" },
    { ACTION_UI_UP, "D-pad" },
    { ACTION_DEBUG_OVERLAY, "Debug overlay" },
};
#define ROWS ((int)(sizeof k_rows / sizeof k_rows[0]))

static SwingEvent s_attack; /* the last one */
static int s_attack_frames; /* it stays framed */
/* The strongest motion of the last second, so that quick swings can be read. */
static f32 s_motion[3];
static int s_motion_age;

void inputtest_open(void)
{
    s_attack = (SwingEvent){ .type = ATTACK_NONE };
    s_attack_frames = 0;
    s_motion[0] = s_motion[1] = s_motion[2] = 0.0f;
    s_motion_age = 0;
}

static f32 length2(const f32 v[3])
{
    return v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
}

bool inputtest_update(void)
{
    if (input_pressed(ACTION_MENU))
        return false;
    SwingEvent attack;
    if (input_attack(&attack)) {
        s_attack = attack;
        s_attack_frames = ATTACK_FRAMES;
    } else if (s_attack_frames > 0) {
        s_attack_frames--;
    }
    f32 now[3];
    input_motion(now);
    if (length2(now) >= length2(s_motion) || ++s_motion_age > MOTION_FRAMES) {
        for (int i = 0; i < 3; i++)
            s_motion[i] = now[i];
        s_motion_age = 0;
    }
    return true;
}

/* For two decimals: not "-0.00". */
static f32 tidy(f32 v)
{
    return fabsf(v) < 0.005f ? 0.0f : v;
}

static f32 row_height(void)
{
    return uitext_line_height() + 2.0f * MENU_ROW_PAD;
}

/* The kinds of controller, laid out as Options' tabs are. */
static void draw_devices(f32 y)
{
    static const char *const k_names[INPUT_DEVICE_COUNT] = {
        [INPUT_DEVICE_GAMECUBE] = "GameCube",
        [INPUT_DEVICE_WIIMOTE] = "Wii Remote",
        [INPUT_DEVICE_WIIMOTE_NUNCHUK] = "Nunchuk",
        [INPUT_DEVICE_CLASSIC] = "Classic",
    };
    const f32 pad = 16.0f;
    const InputDevice remote = input_wiimote_kind(), used = input_last_device();
    f32 x = 0.0f;
    for (int d = INPUT_DEVICE_GAMECUBE; d < INPUT_DEVICE_COUNT; d++)
        x -= (uitext_width(k_names[d]) + pad) * 0.5f;
    x += UI_WIDTH * 0.5f;
    for (int d = INPUT_DEVICE_GAMECUBE; d < INPUT_DEVICE_COUNT; d++) {
        const f32 w = uitext_width(k_names[d]) + pad;
        const bool there = d == INPUT_DEVICE_GAMECUBE  ? input_gamecube_ports() != 0
                           : d == INPUT_DEVICE_WIIMOTE ? remote != INPUT_DEVICE_NONE
                                                       : remote == (InputDevice)d;
        if (d == (int)used)
            menu_draw_focus(x, y, w, row_height());
        uitext_draw_centered(x + w * 0.5f, y + MENU_ROW_PAD,
                             uitext_color(d == (int)used ? UI_OVER
                                          : there        ? UI_NORMAL
                                                         : UI_DISABLED),
                             k_names[d]);
        x += w;
    }
}

/* A row: a name on the left, what it has on the right, framed while lit. */
static void draw_row(f32 x, f32 y, f32 w, bool lit, UiColor color, const char *name,
                     const char *value)
{
    if (lit)
        menu_draw_focus(x, y, w, row_height());
    const GXColor c = uitext_color(lit ? UI_OVER : color);
    uitext_draw(x + MARGIN, y + MENU_ROW_PAD, -1.0f, c, name);
    if (value)
        uitext_draw_right(x + w - MARGIN, y + MENU_ROW_PAD, c, value);
}

/* What the buttons do, with each one's icon on the controller in use, or
 * its name ("Z+Down"). */
static void draw_buttons(f32 x, f32 y, f32 w)
{
    const InputDevice device = input_last_device();
    const f32 icon_h = floorf(uitext_line_height()) - 2.0f; /* as the hint bar's */
    for (int i = 0; i < ROWS; i++, y += row_height()) {
        const InputAction action = k_rows[i].action;
        const f32 right = x + w - MARGIN, icon_y = y + MENU_ROW_PAD + 1.0f;
        if (action == ACTION_UI_UP) {
            const bool up = input_held(ACTION_UI_UP), down = input_held(ACTION_UI_DOWN),
                       left = input_held(ACTION_UI_LEFT), rt = input_held(ACTION_UI_RIGHT);
            draw_row(x, y, w, up || down || left || rt, UI_NORMAL, k_rows[i].name, NULL);
            buttonicon_draw_dpad(right - icon_h, icon_y, icon_h, up, down, left, rt);
            continue;
        }
        const char *button = input_button_name(device, action);
        const bool icon = buttonicon_has(device, action);
        draw_row(x, y, w, input_held(action), button[0] ? UI_NORMAL : UI_DISABLED, k_rows[i].name,
                 icon        ? NULL
                 : button[0] ? button
                             : "-");
        if (icon)
            buttonicon_draw(right - buttonicon_width(device, action, icon_h), icon_y, icon_h,
                            device, action);
    }
}

/* A stick: a box with a dot where it is, its name above and numbers below. */
static void draw_stick(f32 middle, f32 y, const char *name, f32 sx, f32 sy)
{
    const f32 line = uitext_line_height();
    const f32 size = floorf((f32)STICK_ROWS * row_height() - 2.0f * line - 4.0f);
    const f32 x = floorf(middle - size * 0.5f), travel = (size - DOT) * 0.5f - 2.0f;
    uitext_draw_centered(middle, y, uitext_color(UI_NORMAL), name);
    y += line + 2.0f;
    draw2d_rect(x, floorf(y + size * 0.5f), size, 1.0f, uitext_color(UI_FOCUS));
    draw2d_rect(floorf(middle), y, draw2d_pixel_width(), size, uitext_color(UI_FOCUS));
    uiskin_box(x, y, size, size);
    draw2d_rect(x + (size - DOT) * 0.5f + travel * sx, y + (size - DOT) * 0.5f - travel * sy, DOT,
                DOT, uitext_color(sx != 0.0f || sy != 0.0f ? UI_OVER : UI_NORMAL));
    char numbers[32];
    snprintf(numbers, sizeof numbers, "%+.2f %+.2f", tidy(sx), tidy(sy));
    uitext_draw_centered(middle, y + size + 2.0f, uitext_color(UI_DISABLED), numbers);
}

static void draw_attack_and_pointer(f32 x, f32 y, f32 w)
{
    char text[48] = "-";
    /* Holding Attack fills the bar; letting go is the attack. */
    draw_row(x, y, w, false, UI_NORMAL, "Charge", NULL);
    const f32 bar_w = floorf(w * 0.5f), bar_h = uitext_line_height() - 4.0f;
    const f32 bar_x = x + w - MARGIN - bar_w, bar_y = y + MENU_ROW_PAD + 2.0f;
    draw2d_rect(bar_x + 2.0f, bar_y + 2.0f, (bar_w - 4.0f) * input_attack_charge(), bar_h - 4.0f,
                uitext_color(UI_NORMAL));
    uiskin_box(bar_x, bar_y, bar_w, bar_h);
    y += row_height();

    if (s_attack.type != ATTACK_NONE)
        snprintf(text, sizeof text, "%s %d%%", attack_type_name(s_attack.type),
                 (int)(s_attack.strength * 100.0f + 0.5f));
    text[0] = (char)toupper((unsigned char)text[0]);
    draw_row(x, y, w, s_attack_frames > 0, UI_NORMAL, "Attack", text);
    y += row_height();

    const InputPointer p = input_pointer();
    if (p.valid)
        snprintf(text, sizeof text, "%.0f, %.0f%s", p.x, p.y,
                 p.held         ? " held"
                 : !p.on_screen ? " edge"
                                : "");
    draw_row(x, y, w, false, UI_NORMAL, "Pointer", p.valid ? text : "-");
}

/* A column of the motion's, from the right edge: 2 is the first. */
static void draw_column(f32 right, f32 y, int from_right, const char *text)
{
    uitext_draw_right(right - (f32)from_right * COLUMN, y, uitext_color(UI_DISABLED), text);
}

static void draw_motion(f32 x, f32 right, f32 y, const char *name, f32 up, f32 forward, f32 side)
{
    const f32 g[3] = { side, forward, up };
    uitext_draw(x, y, -1.0f, uitext_color(UI_NORMAL), name);
    for (int i = 0; i < 3; i++) {
        char text[16];
        snprintf(text, sizeof text, "%+.2f", tidy(g[i]));
        draw_column(right, y, i, text);
    }
}

/* What's plugged in and, with a Wii Remote, how often it's heard from and
 * how it's moved: for tuning swings (input/swing.h). */
static void draw_info(f32 x, f32 y, f32 w)
{
    const f32 line = uitext_line_height(), half = (w - HALVES_GAP) * 0.5f;
    const f32 right = x + w - MARGIN;
    char ports[16] = "-", reports[16];
    const u32 connected = input_gamecube_ports();
    for (int p = 0, len = 0; p < 4; p++)
        if (connected >> p & 1)
            len += snprintf(ports + len, sizeof ports - len, "%s%d", len ? " " : "", p + 1);
    const GXColor color = uitext_color(UI_NORMAL);
    uitext_draw(x + MARGIN, y, -1.0f, color, "GameCube ports");
    uitext_draw_right(x + half - MARGIN, y, color, ports);
    uitext_draw(x + w - half + MARGIN, y, -1.0f, color, "Keyboard");
    uitext_draw_right(right, y, color,
                      !keyboard_available()  ? "no driver"
                      : keyboard_connected() ? "connected"
                                             : "-");
    if (input_wiimote_kind() == INPUT_DEVICE_NONE)
        return;
    y += line;
    snprintf(reports, sizeof reports, "%d/s", input_wiimote_reports_per_second());
    uitext_draw(x + MARGIN, y, -1.0f, color, "Remote reports");
    uitext_draw_right(x + half - MARGIN, y, color, reports);
    draw_column(right, y, 2, "up");
    draw_column(right, y, 1, "forward");
    draw_column(right, y, 0, "side");
    y += line;
    draw_motion(x + MARGIN, right, y, "Motion (g)", s_motion[0], s_motion[1], s_motion[2]);
    if (s_attack.swung)
        draw_motion(x + MARGIN, right, y + line, "Last swing (g)", s_attack.up, s_attack.forward,
                    s_attack.sideways);
}

void inputtest_draw(void)
{
    const f32 bottom = menu_room_bottom(), line = uitext_line_height();
    uitext_panel(MENU_WINDOW_X, MENU_WINDOW_TOP, MENU_WINDOW_W, bottom - MENU_WINDOW_TOP);
    uiskin_caption(MENU_WINDOW_X + UISKIN_BORDER, MENU_WINDOW_TOP + UISKIN_BORDER,
                   MENU_WINDOW_W - 2.0f * UISKIN_BORDER, "Input test");

    const f32 x = MENU_WINDOW_X + MARGIN, w = MENU_WINDOW_W - 2.0f * MARGIN;
    const f32 half = (w - HALVES_GAP) * 0.5f, right = x + half + HALVES_GAP;
    f32 y = MENU_WINDOW_TOP + line + 16.0f;
    draw_devices(y);
    y += row_height() + 12.0f;
    draw_buttons(x, y, half);
    draw_stick(right + half * 0.25f, y, "Move", input_move_x(), input_move_y());
    draw_stick(right + half * 0.75f, y, "Look", input_look_x(), input_look_y());
    draw_attack_and_pointer(right, y + (f32)STICK_ROWS * row_height(), half);

    const f32 info_y = bottom - (f32)INFO_LINES * line - 16.0f;
    uiskin_divider(x, info_y - 8.0f, w);
    draw_info(x, info_y, w);

    static const MenuHint k_hints[] = { { ACTION_MENU, "Back" }, { ACTION_COUNT, NULL } };
    menu_draw_hints(k_hints);
}

void inputtest_focus_text(char *out, size_t size)
{
    size_t len = (size_t)snprintf(out, size, "Input test:");
    for (int a = 0; a < ACTION_COUNT && len < size; a++)
        if (input_held((InputAction)a))
            len +=
                (size_t)snprintf(out + len, size - len, " %s", input_action_name((InputAction)a));
    if (len == sizeof "Input test:" - 1)
        snprintf(out + len, size - len, " nothing");
}

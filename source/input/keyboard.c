#include <strings.h>

#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <wiikeyboard/keyboard.h>

#include "core/console.h"
#include "core/settings.h"
#include "gfx/screenshot.h"
#include "input/keyboard.h"

static bool s_available;
static bool s_connected;

/* Key repeat: libogc only reports presses and releases, so a held key is
 * repeated here. Tunable from the console ("get keyboard"). */
static int s_repeat_delay_ms = 400;   /* hold this long before repeating */
static int s_repeat_interval_ms = 35; /* then repeat this often */

static int s_repeat_key = -1; /* console key being repeated, or -1 */
static u8 s_repeat_keycode;   /* the physical key, to match its release */
static u64 s_repeat_next;     /* when to repeat next (ticks) */

static void cmd_keyboard(int argc, char **argv);

void keyboard_init(void)
{
    /* No callback: that would also start libogc's stdin thread, which isn't
     * needed. Events are read with KEYBOARD_GetEvent() instead. */
    s_available = (KEYBOARD_Init(NULL) == 0);

    settings_add_int("keyboard.repeat_delay", &s_repeat_delay_ms, 100, 1000,
                     "ms to hold a key before it repeats");
    settings_add_int("keyboard.repeat_interval", &s_repeat_interval_ms, 10, 200,
                     "ms between repeats of a held key");
    console_add_command("keyboard", "keyboard off      stop the keyboard driver until restart",
                        cmd_keyboard);
}

/* libogc key symbol -> console key, or -1 for keys the console ignores.
 * Shift with Up and Down scrolls the output a line, Ctrl with Home and End
 * to its oldest and newest (the modifiers: wiikeyboard/keyboard.h). */
static int console_key_for(u16 symbol, u16 modifiers)
{
    bool shift = MOD_ONESET(modifiers, MOD_ANYSHIFT);
    bool ctrl = MOD_ONESET(modifiers, MOD_ANYCONTROL);
    switch (symbol) {
    case KS_Up:
    case KS_KP_Up: return shift ? CONSOLE_KEY_SCROLL_UP : CONSOLE_KEY_UP;
    case KS_Down:
    case KS_KP_Down: return shift ? CONSOLE_KEY_SCROLL_DOWN : CONSOLE_KEY_DOWN;
    case KS_Home:
    case KS_KP_Home: return ctrl ? CONSOLE_KEY_SCROLL_TOP : CONSOLE_KEY_HOME;
    case KS_End:
    case KS_KP_End: return ctrl ? CONSOLE_KEY_SCROLL_BOTTOM : CONSOLE_KEY_END;
    case KS_Return:
    case KS_KP_Enter: return CONSOLE_KEY_ENTER;
    case KS_BackSpace: return CONSOLE_KEY_BACKSPACE;
    case KS_Delete:
    case KS_KP_Delete: return CONSOLE_KEY_DELETE;
    case KS_Escape: return CONSOLE_KEY_ESCAPE;
    case KS_Left:
    case KS_KP_Left: return CONSOLE_KEY_LEFT;
    case KS_Right:
    case KS_KP_Right: return CONSOLE_KEY_RIGHT;
    case KS_Prior:
    case KS_KP_Prior: return CONSOLE_KEY_PAGE_UP;
    case KS_Next:
    case KS_KP_Next: return CONSOLE_KEY_PAGE_DOWN;
    default: break;
    }
    if (symbol >= 0x20 && symbol < 0x7f)
        return symbol; /* printable ASCII, with Shift already applied */
    return -1;
}

static bool is_console_toggle(u16 symbol)
{
    return symbol == KS_grave || symbol == KS_asciitilde || symbol == KS_f1 || symbol == KS_F1;
}

/* Enter and Escape act once per press; everything else repeats when held. */
static bool repeats(int key)
{
    return key != CONSOLE_KEY_ENTER && key != CONSOLE_KEY_ESCAPE;
}

static void press(const keyboard_event *event)
{
    if (event->symbol == KS_f12 || event->symbol == KS_F12) {
        screenshot_request("F12");
        return;
    }
    if (is_console_toggle(event->symbol)) {
        console_set_open(!console_is_open());
        s_repeat_key = -1;
        return;
    }
    if (!console_is_open())
        return;
    int key = console_key_for(event->symbol, event->modifiers);
    if (key < 0)
        return;
    console_key(key);
    if (repeats(key)) {
        s_repeat_key = key;
        s_repeat_keycode = event->keycode;
        s_repeat_next = gettime() + millisecs_to_ticks(s_repeat_delay_ms);
    }
}

static void update_repeat(void)
{
    if (s_repeat_key < 0)
        return;
    if (!console_is_open()) {
        s_repeat_key = -1;
        return;
    }
    u64 now = gettime();
    if (now < s_repeat_next)
        return;
    console_key(s_repeat_key);
    s_repeat_next += millisecs_to_ticks(s_repeat_interval_ms);
    if (s_repeat_next < now) /* fell behind (a slow frame): don't burst */
        s_repeat_next = now + millisecs_to_ticks(s_repeat_interval_ms);
}

void keyboard_update(void)
{
    if (!s_available)
        return;

    keyboard_event event;
    while (KEYBOARD_GetEvent(&event)) {
        switch (event.type) {
        case KEYBOARD_CONNECTED: s_connected = true; break;
        case KEYBOARD_DISCONNECTED:
            s_connected = false;
            s_repeat_key = -1;
            break;
        case KEYBOARD_PRESSED:
            s_connected = true;
            press(&event);
            break;
        case KEYBOARD_RELEASED:
            if (event.keycode == s_repeat_keycode)
                s_repeat_key = -1;
            break;
        }
    }
    update_repeat();
}

void keyboard_shutdown(void)
{
    if (s_available)
        KEYBOARD_Deinit();
    s_available = s_connected = false;
    s_repeat_key = -1;
}

static void cmd_keyboard(int argc, char **argv)
{
    if (argc == 2 && strcasecmp(argv[1], "off") == 0) {
        /* For tracking down problems: does anything change without the
         * driver running? Takes effect after this frame's keys. */
        console_print("keyboard driver stopped; restart Guar to use the keyboard again");
        console_set_open(false);
        keyboard_shutdown();
        return;
    }
    console_printf("keyboard driver: %s, keyboard: %s", s_available ? "running" : "stopped",
                   s_connected ? "connected" : "not connected");
    console_print("usage: keyboard off");
}

bool keyboard_available(void)
{
    return s_available;
}

bool keyboard_connected(void)
{
    return s_connected;
}

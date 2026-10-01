#include <gccore.h>
#include <wiikeyboard/keyboard.h>

#include "core/console.h"
#include "input/keyboard.h"

static bool s_available;
static bool s_connected;

void keyboard_init(void)
{
    /* No callback: that would also start libogc's stdin thread, which isn't
     * needed. Events are read with KEYBOARD_GetEvent() instead. */
    s_available = (KEYBOARD_Init(NULL) == 0);
}

/* libogc key symbol -> console key, or -1 for keys the console ignores. */
static int console_key_for(u16 symbol)
{
    switch (symbol) {
    case KS_Return:
    case KS_KP_Enter: return CONSOLE_KEY_ENTER;
    case KS_BackSpace: return CONSOLE_KEY_BACKSPACE;
    case KS_Escape: return CONSOLE_KEY_ESCAPE;
    case KS_Up: return CONSOLE_KEY_UP;
    case KS_Down: return CONSOLE_KEY_DOWN;
    case KS_Prior: return CONSOLE_KEY_PAGE_UP;
    case KS_Next: return CONSOLE_KEY_PAGE_DOWN;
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

void keyboard_update(void)
{
    if (!s_available)
        return;

    keyboard_event event;
    while (KEYBOARD_GetEvent(&event)) {
        switch (event.type) {
        case KEYBOARD_CONNECTED: s_connected = true; break;
        case KEYBOARD_DISCONNECTED: s_connected = false; break;
        case KEYBOARD_PRESSED:
            s_connected = true;
            if (is_console_toggle(event.symbol)) {
                console_set_open(!console_is_open());
            } else if (console_is_open()) {
                int key = console_key_for(event.symbol);
                if (key >= 0)
                    console_key(key);
            }
            break;
        case KEYBOARD_RELEASED: break;
        }
    }
}

void keyboard_shutdown(void)
{
    if (s_available)
        KEYBOARD_Deinit();
    s_available = s_connected = false;
}

bool keyboard_available(void)
{
    return s_available;
}

bool keyboard_connected(void)
{
    return s_connected;
}

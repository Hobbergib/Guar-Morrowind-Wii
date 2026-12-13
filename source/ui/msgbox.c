#include <stdio.h>
#include <string.h>

#include "core/log.h"
#include "ui/msgbox.h"

static bool s_open;
static bool s_marked; /* a button was chosen: closes on the next frame */
static int s_chosen;  /* which (the box's mButtonPressed) */
static int s_last_pressed = -1;
static int s_focus;
static int s_count;
static char s_text[MSGBOX_TEXT];
static char s_labels[MSGBOX_LABEL_BYTES];
static unsigned short s_label_at[MSGBOX_BUTTONS];

void msgbox_show(const char *text, const char *const *labels, int count)
{
    if (count < 1)
        return;
    if (count > MSGBOX_BUTTONS)
        count = MSGBOX_BUTTONS;
    if (s_open)
        log_warn("msgbox", "replacing an interactive message box that was not answered yet");
    snprintf(s_text, sizeof s_text, "%s", text);
    size_t used = 1; /* s_labels[0] is the empty label */
    s_labels[0] = '\0';
    bool cut = false;
    for (int i = 0; i < count; i++) {
        size_t len = strlen(labels[i]);
        if (used + len + 1 > sizeof s_labels) {
            s_label_at[i] = 0;
            cut = true;
            continue;
        }
        memcpy(s_labels + used, labels[i], len + 1);
        s_label_at[i] = (unsigned short)used;
        used += len + 1;
    }
    if (cut)
        log_warn("msgbox", "a message box's buttons are longer than %d bytes: some shown empty",
                 MSGBOX_LABEL_BYTES);
    s_count = count;
    s_focus = 0;
    s_open = true;
    s_marked = false;
    s_chosen = -1;
    s_last_pressed = -1;
}

bool msgbox_is_open(void)
{
    return s_open;
}

const char *msgbox_text(void)
{
    return s_open ? s_text : "";
}

int msgbox_button_count(void)
{
    return s_open ? s_count : 0;
}

const char *msgbox_button(int i)
{
    return s_open && i >= 0 && i < s_count ? s_labels + s_label_at[i] : "";
}

int msgbox_focus(void)
{
    return s_focus;
}

/* InteractiveMessageBox::onControllerButtonEvent's D-pad. */
void msgbox_move(int dir)
{
    if (!s_open || s_marked || s_count <= 1)
        return;
    if (s_count == 2 && s_focus == (dir < 0 ? 0 : 1))
        return;
    s_focus = (s_focus + (dir < 0 ? -1 : 1) + s_count) % s_count;
}

void msgbox_set_focus(int i)
{
    if (s_open && !s_marked && i >= 0 && i < s_count)
        s_focus = i;
}

/* InteractiveMessageBox::buttonActivated (not immediate). */
void msgbox_choose_button(int i)
{
    if (!s_open || s_marked || i < 0 || i >= s_count)
        return;
    s_marked = true;
    s_chosen = i;
}

void msgbox_choose(void)
{
    msgbox_choose_button(s_focus);
}

void msgbox_back(void)
{
    if (s_count == 1)
        msgbox_choose_button(0);
}

void msgbox_frame(void)
{
    if (!s_open || !s_marked)
        return;
    s_last_pressed = s_chosen;
    s_open = false;
    s_marked = false;
}

int msgbox_read_pressed(void)
{
    int pressed = s_last_pressed;
    s_last_pressed = -1;
    return pressed;
}

void msgbox_clear(void)
{
    s_open = false;
    s_marked = false;
    s_last_pressed = -1;
}

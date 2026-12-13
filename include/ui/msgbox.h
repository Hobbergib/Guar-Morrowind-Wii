/*
 * msgbox.h - a script's MessageBox with buttons: OpenMW's
 * InteractiveMessageBox and the part of its MessageBoxManager that keeps
 * the button pressed (apps/openmw/mwgui/messagebox.cpp).
 *
 * A MessageBox with buttons opens this box in the middle of the screen. It
 * takes the controller (ui/msgboxview.h) until a button is chosen; while
 * it's open MenuMode is 1 and game time and the world wait (the player,
 * doors), as OpenMW's isGuiMode() counts the box, and scripts go on. The chosen button closes the
 * box on the next msgbox_frame() (OpenMW's onFrame), and then GetButtonPressed gives its number
 * once (later calls -1, until another box is answered). Opening a box while one is still open
 * replaces it, with a warning, as OpenMW does.
 *
 * The controller's rules are OpenMW's (onControllerButtonEvent): the first
 * button is focused; up or left and down or right move the focus round,
 * except that two buttons don't wrap; A chooses the focused one; B chooses
 * the only one when there's just one.
 *
 * Plain C, tested on a PC (tests/host/test_msgbox.c).
 *
 * Memory: static only (.bss): the text and the buttons' labels, about
 * 6 KB; nothing is allocated.
 */
#ifndef GUAR_UI_MSGBOX_H
#define GUAR_UI_MSGBOX_H

#include <stdbool.h>

#include "script/scriptvm.h" /* the limits: a script's message and its buttons */

#define MSGBOX_TEXT        SCRIPTVM_TEXT    /* as long as a script's message can be */
#define MSGBOX_LABEL_BYTES 3072             /* all the buttons' labels, with their ends */
#define MSGBOX_BUTTONS     SCRIPTVM_BUTTONS /* as many as a MessageBox can have */

/* Opens the box: the message and its buttons (count >= 1). Labels that
 * don't fit in MSGBOX_LABEL_BYTES are shown empty, with a warning. */
void msgbox_show(const char *text, const char *const *labels, int count);

bool msgbox_is_open(void);

/* The open box's message, buttons and focused button. */
const char *msgbox_text(void);
int msgbox_button_count(void);
const char *msgbox_button(int i);
int msgbox_focus(void);

/* The controller: dir -1 is up or left, 1 down or right. */
void msgbox_move(int dir);
void msgbox_set_focus(int i); /* the pointer is over a button */
void msgbox_choose(void);     /* A: the focused button */
void msgbox_back(void);       /* B: the only button, when there's one */
void msgbox_choose_button(int i);

/* MessageBoxManager::onFrame: a chosen box closes, and its button is the
 * one GetButtonPressed gives. Call once a frame. */
void msgbox_frame(void);

/* GetButtonPressed: the button last chosen, once; -1 when there's none. */
int msgbox_read_pressed(void);

/* Closes any box and forgets the button pressed (MessageBoxManager::clear). */
void msgbox_clear(void);

#endif

/*
 * msgboxview.h - the message box with buttons on screen (ui/msgbox.h):
 * laid out as OpenMW's InteractiveMessageBox (the text up to 400 wide,
 * buttons in a row under it when they fit within its width, else one
 * under another, in columns when that's taller than the room above the
 * hint bar: the Wii's screen is smaller), and the controller that
 * answers it.
 *
 * Memory: static only (.bss), about 4 KB: where each button goes.
 */
#ifndef GUAR_UI_MSGBOXVIEW_H
#define GUAR_UI_MSGBOXVIEW_H

/* Reads input for the open box: the D-pad or the pointer moves the focus,
 * A chooses, B chooses the only button. It takes the frame's input
 * (input_consume), so the game neither walks nor opens doors. Then closes
 * a chosen box (msgbox_frame). Call once a frame, before what moves the
 * game. */
void msgboxview_update(void);

/* Draws the open box. Between draw2d_begin() and video_end_frame(). */
void msgboxview_draw(void);

/* What's focused, for scripted runs: "Message box: Yes" ("" when closed). */
const char *msgboxview_focus_text(void);

#endif

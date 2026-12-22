/*
 * consolepad.h - the console without a keyboard: an on-screen keyboard
 * (ui/padkeys.h) under the console, typed with a controller, for the Wii
 * without its USB keyboard and for Dolphin (whose Linux and macOS versions
 * don't pass keys on). The main menu's Console opens it.
 *
 * The D-pad moves between keys (or the Wii Remote's pointer is over one),
 * A types it, B deletes, 1 and 2 (L and R, ZL and ZR) go back and forward
 * through the commands typed before, Jump runs the line, the stick (the
 * GameCube controller's, the Nunchuk's, the Classic Controller's left)
 * scrolls the output, and Start or + closes the console. HOME doesn't exit Guar meanwhile
 * (Dolphin's default keys put it on Enter). While it's open the keyboard takes the controller
 * (input_consume), so the game doesn't walk or open doors, but it goes on
 * (a coc loads, scripts run), as with the USB keyboard.
 *
 * Memory: static only (.bss), a few bytes.
 */
#ifndef GUAR_UI_CONSOLEPAD_H
#define GUAR_UI_CONSOLEPAD_H

#include <stdbool.h>

/* Opens the console with the keyboard. */
void consolepad_open(void);

/* Open while the console is (closing the console closes it). */
bool consolepad_is_open(void);

/* Reads input and types. Call once a frame while open, before what moves
 * the game: it takes the frame's input. */
void consolepad_update(void);

/* Where the console's output ends and the keyboard starts. */
float consolepad_top(void);

/* Draws the keyboard and its hints. Between draw2d_begin() and
 * video_end_frame(). */
void consolepad_draw(void);

/* What's focused, for scripted runs: "Console keys: q" ("" when closed). */
const char *consolepad_focus_text(void);

#endif

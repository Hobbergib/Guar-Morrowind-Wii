/*
 * keyboard.h - USB keyboard support (libogc's wiikeyboard).
 *
 * For now the keyboard drives the debug console: ` or F1 opens and closes
 * it, and while it's open every key goes to it. Later the keyboard also
 * becomes a game controller with its own binding table (see
 * docs/architecture.md).
 *
 * Plug the keyboard into either USB port on the back of the Wii, before or
 * after starting. Dolphin can emulate a keyboard, but only its Windows
 * version reads the keys.
 *
 * libogc reads the keyboard on its own thread and queues events on the
 * general heap (a few bytes each, freed as they're read every frame).
 */
#ifndef GUAR_INPUT_KEYBOARD_H
#define GUAR_INPUT_KEYBOARD_H

#include <stdbool.h>

void keyboard_init(void);

/* Call once per frame: handles the keys typed since the last call. */
void keyboard_update(void);

/* Stops the keyboard driver before returning to the loader. */
void keyboard_shutdown(void);

bool keyboard_available(void); /* the keyboard driver started */
bool keyboard_connected(void); /* a keyboard is plugged in */

#endif

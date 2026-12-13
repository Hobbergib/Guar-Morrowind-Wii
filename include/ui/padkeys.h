/*
 * padkeys.h - the console's on-screen keyboard's keys (ui/consolepad.h):
 * where each one is and what pressing it does to the console's command
 * line, for typing with a controller.
 *
 * Twelve columns, six rows: digits, letters, the symbols MWScript and the
 * console's commands use, space, the cursor, delete, and words to pick
 * whole ("coc \"", "player->", "set", "to"). MWScript, IDs and the
 * console's commands don't care about case, so there's no Shift. A word
 * that starts with a space (" to ") leaves it out at the start of the line
 * or after a space.
 *
 * Plain C, tested on a PC (tests/host/test_padkeys.c). Memory: a constant
 * table.
 */
#ifndef GUAR_UI_PADKEYS_H
#define GUAR_UI_PADKEYS_H

#include "ui/focus.h"

#define PADKEYS_COLUMNS 12
#define PADKEYS_ROWS    6

int padkeys_count(void);

/* Each key's place, in the box (x, y, w, h) the keyboard fills, with gap
 * between keys. rects has room for padkeys_count(). */
void padkeys_layout(UiRect *rects, float x, float y, float w, float h, float gap);

/* What the key shows ("q", "Space", "coc \""). */
const char *padkeys_label(int key);

/* Presses it: types into the console's command line, or moves the
 * cursor, deletes, or runs the line (Enter). */
void padkeys_press(int key);

#endif

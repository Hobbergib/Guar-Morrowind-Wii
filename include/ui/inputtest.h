/*
 * inputtest.h - the input test: what the game gets from the controllers. A
 * screen of the main menu's (ui/menu.h), in the same window as Options.
 *
 * Along the top the four kinds of controller: the one used last is framed,
 * and those that aren't there are dim. On the left what the buttons do, each
 * with its button on that controller, framed while it's held. On the right
 * the sticks (a Wii Remote looks by pointing at the screen's edges), an
 * attack charging, the last one, and the pointer. At the bottom what's
 * plugged in and, with a Wii Remote, how it's moved (docs/development.md,
 * "The input test").
 *
 * Every button can be tried here but Start or +, which goes back (and HOME,
 * or Start and Z together, which exits Guar as everywhere).
 *
 * Memory: static only (.bss), under 100 bytes.
 */
#ifndef GUAR_UI_INPUTTEST_H
#define GUAR_UI_INPUTTEST_H

#include <stdbool.h>
#include <stddef.h>

void inputtest_open(void);

/* Reads the controllers: once a frame while it's open. False: back. */
bool inputtest_update(void);

void inputtest_draw(void);

/* What's held, for scripted runs: "Input test: Activate Jump", or
 * "Input test: nothing". */
void inputtest_focus_text(char *out, size_t size);

#endif

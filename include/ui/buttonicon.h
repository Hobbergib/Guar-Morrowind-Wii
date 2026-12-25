/*
 * buttonicon.h - a controller's buttons drawn as small icons, for button
 * prompts (the hint bar): the button's shape and color with its label on
 * it, so "A" on a GameCube controller is a green circle and on a Wii
 * Remote a white one. Drawn from shapes, not pictures: one anti-aliased
 * circle texture (a pill is its two halves with its middle stretched) and
 * rectangles for the D-pad.
 *
 * Memory: the circle, 32 x 32 IA4 (1 KB), in .bss.
 */
#ifndef GUAR_UI_BUTTONICON_H
#define GUAR_UI_BUTTONICON_H

#include <stdbool.h>

#include "input/input.h"

/* Builds the circle texture. Call once, after video_init(). */
void buttonicon_init(void);

/* Whether the action has an icon on this device (combos like Start+Z
 * don't), and how wide it is drawn h tall. */
bool buttonicon_has(InputDevice device, InputAction action);
float buttonicon_width(InputDevice device, InputAction action, float h);

/* Draws it with its top-left corner at (x, y), h tall; returns its width. */
float buttonicon_draw(float x, float y, float h, InputDevice device, InputAction action);

/* The D-pad, h square, with these of its arms lit. */
void buttonicon_draw_dpad(float x, float y, float h, bool up, bool down, bool left, bool right);

#endif

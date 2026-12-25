/*
 * focus.h - which item the D-pad moves to, and which one the pointer is
 * over: the focus model every menu shares (docs/architecture.md, "UI").
 *
 * Items are rectangles on the UI canvas. Moving picks the nearest item
 * whose middle lies that way, counting sideways distance double, so a
 * straight neighbor wins over a diagonal one; with wrap, a move off the
 * end goes round to the far side. Plain C, tested on a PC
 * (tests/host/test_focus.c).
 */
#ifndef GUAR_UI_FOCUS_H
#define GUAR_UI_FOCUS_H

#include <stdbool.h>

typedef struct UiRect {
    float x, y, w, h;
} UiRect;

/* The item to focus after moving (dx, dy) (one of them -1 or 1, the other
 * 0; y grows down) from current. Returns current if there's nowhere to go,
 * and 0 when current is out of range (nothing focused yet). */
int focus_move(const UiRect *items, int count, int current, int dx, int dy, bool wrap);

/* Whether (x, y) is in the item; and the item at (x, y), or -1. */
bool focus_at_rect(const UiRect *item, float x, float y);
int focus_at(const UiRect *items, int count, float x, float y);

#endif

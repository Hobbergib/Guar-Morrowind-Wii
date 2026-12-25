/*
 * uiskin.h - windows, boxes and buttons drawn with the game's own window
 * textures, as OpenMW's MyGUI skins draw them (files/data/mygui):
 *
 * - a window (MW_Window): the background, see-through by ui.transparency
 *   (OpenMW's menu transparency), inside the thick border;
 * - a caption (MW_Caption): the window's title with a head block either
 *   side of it;
 * - a box (MW_Box): the thin border, around a part of a window;
 * - a button (MW_Button): the button frame;
 * - a divider (menu_divider.dds), a line across a window.
 *
 * The pieces come from the pack (tools/converter/uiskin.py: ui/PIECE.gtx, the
 * player's own textures\menu_*.dds). Without them (an older pack) each is
 * drawn as before: a flat panel with a line around it.
 *
 * Memory: one block of MEM2 for the pieces (about 50 KB), taken once at
 * start-up.
 */
#ifndef GUAR_UI_UISKIN_H
#define GUAR_UI_UISKIN_H

#include <stdbool.h>

#include <gccore.h>

#define UISKIN_BORDER       4.0f  /* the thick border */
#define UISKIN_CAPTION_H    20.0f /* the head blocks' height (HB_ALL) */
#define UISKIN_BUTTON_FRAME 4.0f  /* the button frame */

/* After gamedata_init(); registers ui.transparency. */
void uiskin_init(void);

/* Whether the pack had every piece. */
bool uiskin_ready(void);

/* What's behind the menus' text: black, letting ui.transparency through. */
GXColor uiskin_background(void);

void uiskin_window(f32 x, f32 y, f32 w, f32 h);

/* A caption across a window's top, inside the border at y: the title
 * centred in the menus' font, the head blocks filling the rest. */
void uiskin_caption(f32 x, f32 y, f32 w, const char *title);

void uiskin_box(f32 x, f32 y, f32 w, f32 h);
void uiskin_button(f32 x, f32 y, f32 w, f32 h);
void uiskin_divider(f32 x, f32 y, f32 w);

#endif

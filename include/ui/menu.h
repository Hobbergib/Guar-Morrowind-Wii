/*
 * menu.h - the game's menus: Start or + opens the main menu, as Esc does in
 * OpenMW, and the game waits while it's open.
 *
 * The main menu has OpenMW's Return, Options and Exit, plus the console
 * for controllers (ui/consolepad.h), Guar's other pages (the model viewer)
 * and the input test (ui/inputtest.h) until they have a better home.
 * Options is the settings menu (ui/optionsmenu.h).
 *
 * Every menu uses one focus model (ui/focus.h): the D-pad moves focus, the
 * Wii Remote's pointer focuses what it's over, A uses it, B goes back. A
 * hint bar at the bottom names the buttons for the controller in use.
 *
 * Memory: static only (.bss), a few KB; nothing is allocated.
 */
#ifndef GUAR_UI_MENU_H
#define GUAR_UI_MENU_H

#include <stdbool.h>

#include "input/input.h"

#define MENU_MAX_PAGES 4

typedef enum MenuEvent {
    MENU_EVENT_NONE,
    MENU_EVENT_PAGE,    /* go to the page menu_update() names */
    MENU_EVENT_EXIT,    /* back to the Homebrew Channel */
    MENU_EVENT_CONSOLE, /* open the console with its on-screen keyboard */
} MenuEvent;

/* The pages besides the current one, by name ("Model viewer"), with their
 * numbers; called when the menu opens. */
void menu_set_pages(const char *const *names, const int *numbers, int count);

void menu_open(void);
/* With the input test showing: for when there's nothing else to. */
void menu_open_inputtest(void);
void menu_close(void);
bool menu_is_open(void);

/* Reads input and moves through the menus. Call once a frame while open;
 * returns what main.c has to do (*page for MENU_EVENT_PAGE). */
MenuEvent menu_update(int *page);

/* Draws the open menu over whatever is on screen. Between draw2d_begin()
 * and video_end_frame(). */
void menu_draw(void);

/* What's focused, for scripted runs: "Main menu: Options", "Options,
 * Graphics: View distance" ("" when closed). */
const char *menu_focus_text(void);

/* Shared by the menus. */

/* The window of those that fill the screen (Options, the input test): from
 * here to menu_room_bottom(). A row in it is a line of text with this much
 * above and below. */
#define MENU_WINDOW_X   56.0f
#define MENU_WINDOW_W   (UI_WIDTH - 2.0f * MENU_WINDOW_X)
#define MENU_WINDOW_TOP 32.0f
#define MENU_ROW_PAD    3.0f

/* An action that was pressed this frame, or held long enough to repeat. */
bool menu_repeat(InputAction action);

/* The hint bar at the bottom of the screen: pairs of actions and what they
 * do here, ending with ACTION_COUNT. */
typedef struct MenuHint {
    InputAction action;
    const char *what;
} MenuHint;
void menu_draw_hints(const MenuHint *hints);

/* The hint bar's height: a line of text inside the window border. */
float menu_hints_height(void);

/* Where the menus' room ends: a gap above the hint bar. Every menu keeps
 * its windows between UI_SAFE_Y and this. */
float menu_room_bottom(void);

/* The pointer, while it's what the player is using: true, with where it
 * is, once it has moved over the screen, until a D-pad direction is
 * pressed. A pointer resting still (or aimed by accident) never takes focus
 * from the D-pad. Call once a frame, from the open menu's update. */
bool menu_pointer(float *x, float *y);

/* A focused item's highlight. */
void menu_draw_focus(float x, float y, float w, float h);

#endif

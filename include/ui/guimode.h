/*
 * guimode.h - whether a window of the game's has the player: a message box
 * with buttons, or a talk. OpenMW's WindowManager::isGuiMode, without the
 * console and the main menu, which each have a rule of their own.
 *
 * While one does it takes the controller, and the world waits: nobody moves,
 * and game time stands still. Scripts run (MenuMode says so), and cells load.
 */
#ifndef GUAR_UI_GUIMODE_H
#define GUAR_UI_GUIMODE_H

#include <stdbool.h>

bool guimode_window(void);

#endif

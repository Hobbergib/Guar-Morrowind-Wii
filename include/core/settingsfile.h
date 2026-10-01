/*
 * settingsfile.h - loads and saves settings.cfg in the data folder.
 *
 * Load it after every module has registered its settings. After that, any
 * change from the console saves the file straight away (core/settings.h,
 * settings_changed()), so nothing is lost if the game is switched off.
 */
#ifndef GUAR_CORE_SETTINGSFILE_H
#define GUAR_CORE_SETTINGSFILE_H

#include <stdbool.h>

void settingsfile_load(void);
bool settingsfile_save(void);

#endif

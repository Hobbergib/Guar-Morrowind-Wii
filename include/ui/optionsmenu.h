/*
 * optionsmenu.h - Options: every registered setting (core/settings.h), on
 * tabs, as the roadmap's Phase 6 lays them out (Graphics, Gameplay, Audio,
 * Controls, Debug; Content shows what built the pack).
 *
 * A setting's tab comes from its key (a table in optionsmenu.c; anything
 * not in it goes on Debug, so every setting can be reached). Left and
 * right change the focused setting by its step (settings_step()); A turns
 * an on/off one on or off; Jump puts it back to its default. A panel under
 * the list says what the setting does, its default and its range. Changes
 * apply at once and settings.cfg is saved when Options closes.
 */
#ifndef GUAR_UI_OPTIONSMENU_H
#define GUAR_UI_OPTIONSMENU_H

#include <stdbool.h>
#include <stddef.h>

void optionsmenu_open(void);

/* Returns false when Options closes (B). */
bool optionsmenu_update(void);
void optionsmenu_draw(void);

/* "Options, Graphics: View distance". */
void optionsmenu_focus_text(char *buf, size_t size);

#endif

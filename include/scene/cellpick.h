/*
 * cellpick.h - debug console commands that change placed objects through
 * the world state (world/worldstate.h), to test it before scripts and the
 * player can: "pick" names the object the camera looks at, "disable" and
 * "enable" hide and show it, "nudge" moves it, "unmove" puts it back.
 *
 * Memory: the last picked object's name in .bss.
 */
#ifndef GUAR_SCENE_CELLPICK_H
#define GUAR_SCENE_CELLPICK_H

/* Adds the commands (scene/cellview.c calls it). */
void cellpick_init(void);

#endif

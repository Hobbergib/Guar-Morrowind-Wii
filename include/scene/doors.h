/*
 * doors.h - doors that swing, as OpenMW's (World::activateDoor,
 * processDoors, rotateDoor): using one opens it, or closes it if it's open
 * (or turns it back if it's moving), turning 90 degrees a second about its
 * origin (the hinge, in Morrowind's door models), between where its cell
 * placed it and 90 degrees past that. A door that would swing further into
 * the player or an actor holds still that frame and keeps trying (one already
 * touching them can still turn away); an actor makes way for it. Where a
 * door is, open or shut, is a
 * world-state move (world/worldstate.h), so it stays that way; shut again,
 * the move is cleared.
 *
 * Memory: up to 16 doors moving at once, and up to 256 of a door's
 * triangles round someone (9 KB), .bss.
 */
#ifndef GUAR_SCENE_DOORS_H
#define GUAR_SCENE_DOORS_H

#include <gccore.h>

#include "world/cellslots.h"

/* Uses the swinging door ref of the cell in slot. */
void doors_use(CellSlot *slot, u32 ref);

/* Whether it's turning now (DoorState: not Idle). */
bool doors_moving(const CellSlot *slot, u32 ref);

/* Turns the moving doors for dt seconds; they stop short of people, and of
 * the player when walking. */
void doors_update(f32 dt, bool walking);

/* Forgets the moving doors (their cells are going): they stay where they
 * are, as OpenMW leaves doors whose cells unload. */
void doors_clear(void);

#endif

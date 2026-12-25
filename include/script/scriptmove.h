/*
 * scriptmove.h - the game's functions that move, turn and scale objects,
 * as OpenMW's MWScript transformation extensions do (apps/openmw/mwscript/
 * transformationextensions.cpp):
 *
 *   SetPos, Move, MoveWorld         a new position (Move along the object's
 *                                   own axes, so much a second)
 *   SetAngle, Rotate                a new turn (degrees; Rotate so much a
 *                                   second)
 *   Position, PositionCell          somewhere else, turned about z
 *   SetAtStart                      back where its cell placed it
 *   GetScale, SetScale, ModScale    its size
 *
 * Objects move in the world state (world/worldstate.h: WS_MOVED; drawn
 * where they are now, scene/cellstate.c); the player moves on the cell page
 * (scene/cellview.h), and Position or PositionCell sends them there as a
 * door does. Each with an explicit reference too ("chest"->SetPos z 100).
 *
 * Creatures and NPCs that go to another cell are there from then on
 * (scene/strays.h). Other objects don't cross cells yet: one moved within
 * the outside keeps its cell (drawn while that cell is loaded); one sent to
 * another cell by PositionCell leaves its own (WS_ELSEWHERE) and isn't drawn
 * anywhere.
 *
 * Memory: none of its own.
 */
#ifndef GUAR_SCRIPT_SCRIPTMOVE_H
#define GUAR_SCRIPT_SCRIPTMOVE_H

/* Adds the functions (script/scriptops.c calls it). */
void scriptmove_init(void);

#endif

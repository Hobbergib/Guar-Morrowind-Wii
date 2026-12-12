/*
 * scriptops.h - the game's script functions, as OpenMW's MWScript
 * extensions do them (apps/openmw/mwscript), added to the interpreter
 * (script/scriptvm.h) at start-up. So far:
 *
 *   Enable, Disable, GetDisabled    the world state's WS_DISABLED (the
 *                                   player can't be disabled)
 *   StartScript, StopScript,        the global scripts (script/
 *   ScriptRunning                   globalscripts.h)
 *   GetDistance, GetPos             where objects are now
 *   GetSecondsPassed, Random,       the frame's time; [0, n); the console
 *   MenuMode, CellChanged           is open; the player changed cells
 *   GetJournalIndex                 0: no journal yet (Phase 9)
 *   OnActivate                      0: activating scripted objects comes
 *                                   with the game's activation (Phase 10)
 *
 * Each with an explicit reference too where OpenMW has one ("chest"->
 * Disable): the player, or an object in the active cells
 * (localscripts_find).
 *
 * Memory: none of its own.
 */
#ifndef GUAR_SCRIPT_SCRIPTOPS_H
#define GUAR_SCRIPT_SCRIPTOPS_H

void scriptops_init(void);

#endif

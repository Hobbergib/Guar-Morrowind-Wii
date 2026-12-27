/*
 * scriptops.h - the game's script functions, as OpenMW's MWScript
 * extensions do them (apps/openmw/mwscript), added to the interpreter
 * (script/scriptvm.h) at start-up. So far:
 *
 *   Enable, Disable, GetDisabled    the world state's WS_DISABLED (the
 *                                   player can't be disabled)
 *   StartScript, StopScript,        the global scripts (script/
 *   ScriptRunning                   globalscripts.h)
 *   GetDistance, GetPos, GetAngle,  where objects are now, how they're
 *   GetStartingPos, GetStartingAngle  turned, where their cells placed them
 *   GetSecondsPassed, Random,       the frame's time; [0, n); the console
 *   MenuMode, CellChanged           or a window is open; the player
 *                                   changed cells
 *   OnActivate                      0: activating scripted objects comes
 *                                   with the game's activation (Phase 10)
 *
 * Each with an explicit reference too where OpenMW has one ("chest"->
 * Disable): the player, or an object in the active cells
 * (localscripts_find).
 *
 * Moving, turning and scaling them: script/scriptmove.h. Telling actors
 * what to do: script/scriptai.h. Talks and quests: script/scripttalk.h. What
 * people have: script/scriptitems.h.
 *
 * Memory: none of its own.
 */
#ifndef GUAR_SCRIPT_SCRIPTOPS_H
#define GUAR_SCRIPT_SCRIPTOPS_H

#include <stdbool.h>

#include "script/scripttarget.h"
#include "script/scriptvm.h"

void scriptops_init(void);

/* For the modules of game functions (script/scriptmove.c). How a function
 * finds the object it works on: OpenMW's ImplicitRef (the run's target)
 * and ExplicitRef (pops the ID); required: an error if there's none, as
 * OpenMW throws. */
typedef bool (*ScriptGetRef)(ScriptRuntime *rt, ScriptTarget *out, bool required);
bool scriptops_implicit(ScriptRuntime *rt, ScriptTarget *out, bool required);
bool scriptops_explicit(ScriptRuntime *rt, ScriptTarget *out, bool required);

/* The argument at the top of the stack, popped: a string literal, a float. */
const char *scriptops_pop_string(ScriptRuntime *rt);
float scriptops_pop_float(ScriptRuntime *rt);

/* Says something to the console and the log, as OpenMW's report(): once
 * per script and message, but every time for the console's line
 * (script/scriptrun.h). */
void scriptops_report(ScriptRuntime *rt, const char *message);

/* The frame's duration (GetSecondsPassed, Move, Rotate): at most 0.2 s. */
float scriptops_frame_seconds(void);

#endif

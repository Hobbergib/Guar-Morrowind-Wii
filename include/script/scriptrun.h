/*
 * scriptrun.h - running the game's compiled scripts on the Wii: the
 * interpreter (script/scriptvm.h) with the game behind it, as OpenMW's
 * MWScript::InterpreterContext.
 *
 * A run has a target (script/scripttarget.h), OpenMW's implicit reference:
 * the object a local script belongs to (script/localscripts.h), a global
 * script's target if it was started on one, or none (the console's
 * "script <id>"). Its variables are the target's: the object's
 * (script/scriptlocals.h), or the global script's own. Globals are the
 * game's (world/globals.h); MessageBox shows its text on the cell page for
 * as long as OpenMW shows it (fMessageTimePerChar a character); Report goes
 * to the console. The game's functions are in script/scriptops.c.
 *
 * Memory: the console's runs' locals, and the reports already made
 * (REPORTED_MAX hashes), .bss (SCRIPTRUN_LOCALS of each type; a script
 * with more isn't run from the console, and says so).
 */
#ifndef GUAR_SCRIPT_SCRIPTRUN_H
#define GUAR_SCRIPT_SCRIPTRUN_H

#include <stdbool.h>
#include <stddef.h>

#include "script/scriptstore.h"
#include "script/scripttarget.h"

#define SCRIPTRUN_LOCALS 256

void scriptrun_init(void);

/* Runs a script with a target (its locals are the target's). False, with
 * why in error, if it stopped with an error. */
bool scriptrun_run(const LoadedScript *script, ScriptTarget *target, char *error,
                   size_t error_size);

/* The same for a program of its own, named so in errors. */
bool scriptrun_program(const ScriptProgram *program, const char *name, ScriptTarget *target,
                       char *error, size_t error_size);

/* What an answer in a talk does (game/talking.h), run on whoever says it: it
 * goes on past an instruction Guar doesn't have. */
bool scriptrun_result(const ScriptProgram *program, const char *name, ScriptTarget *target,
                      char *error, size_t error_size);

/* A dialogue's text as who says it, its %Names filled in (OpenMW's
 * fixDefinesDialog). */
void scriptrun_fill_in(ScriptTarget *who, const char *text, char *out, size_t size);

/* The console's line ("the line" in errors): its reports (an expression's
 * value, a function's complaint) go to the console and the log every time,
 * and a function Guar lacks isn't counted for the scripts command (the
 * game's scripts' missing functions). Other runs' reports are said once
 * per script and message (the console, and the log as a warning). */
bool scriptrun_line(const ScriptProgram *program, ScriptTarget *target, char *error,
                    size_t error_size);

/* Runs a script once by its ID with fresh locals and no target (the
 * console). False (with why) if it isn't in the pack or stopped. */
bool scriptrun_once(const char *name, char *error, size_t error_size);

/* For the game's functions: the run's target (has_ref false: none). */
ScriptTarget *scriptrun_target(ScriptRuntime *rt);

/* The player as a target. */
void scriptrun_player(ScriptTarget *out);

/* An explicit reference ("player"->, "fargoth"->): the player, or an
 * object in the active cells (localscripts_find). False if neither. */
bool scriptrun_find(const char *id, ScriptTarget *out);

#endif

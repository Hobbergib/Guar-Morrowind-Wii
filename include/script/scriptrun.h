/*
 * scriptrun.h - running the game's compiled scripts on the Wii: the
 * interpreter (script/scriptvm.h) with the game behind it, as OpenMW's
 * MWScript::InterpreterContext.
 *
 * So far a script runs once, from the console ("script <id>"), with its
 * own fresh local variables: the game's functions (Enable, AddItem...)
 * come as the systems they need do, so most of the game's scripts stop at
 * their first one, with the error in the console and the log. Globals are
 * the game's (world/globals.h); MessageBox shows its text as the cell
 * page's message, for as long as OpenMW shows it (fMessageTimePerChar a
 * character); Report goes to the console.
 *
 * Memory: the locals of a run, .bss (SCRIPTRUN_LOCALS of each type; a
 * script with more isn't run, and says so).
 */
#ifndef GUAR_SCRIPT_SCRIPTRUN_H
#define GUAR_SCRIPT_SCRIPTRUN_H

#include <stdbool.h>
#include <stddef.h>

#define SCRIPTRUN_LOCALS 256

void scriptrun_init(void);

/* Runs a script once by its ID. False (with why in error) if it isn't in
 * the pack or stopped with an error. */
bool scriptrun_once(const char *name, char *error, size_t error_size);

#endif

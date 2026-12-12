/*
 * scriptfmt.h - MWScript's message text: OpenMW's MessageFormatParser and
 * the formatting of MessageBox and Report (components/interpreter/
 * miscopcodes.hpp, which formats with std::format; here with snprintf, to
 * the same result), then its "defines" (defines.cpp): ^PCName, %PCRace,
 * the cell's name, key bindings and global variables, by name.
 */
#ifndef GUAR_SCRIPT_SCRIPTFMT_H
#define GUAR_SCRIPT_SCRIPTFMT_H

#include <stdbool.h>
#include <stddef.h>

#include "script/scriptvm.h"

/* Formats text, taking its values off the stack as OpenMW does (the run
 * fails if they aren't there), then fills in the defines for a message
 * box. The result is cut to size. */
void scriptfmt_message(ScriptRuntime *rt, const char *text, char *out, size_t size);

/* OpenMW's fixDefinesMsgBox (dialogue false) and fixDefinesDialog (true). */
void scriptfmt_defines(ScriptContext *context, const char *text, bool dialogue, char *out,
                       size_t size);

#endif

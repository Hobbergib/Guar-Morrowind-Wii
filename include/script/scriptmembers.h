/*
 * scriptmembers.h - other scripts' variables ("fargoth".talked,
 * MyQuest.stage), found as OpenMW's InterpreterContext finds them
 * (getMemberLocals): those of the first object with that ID, in the active
 * cells or anywhere (pack/farrefs.bin has all that scripts name), whose
 * script needn't have run yet; or a global script's, running or not.
 *
 * Memory: none of its own; the variables are script/scriptlocals.h's.
 */
#ifndef GUAR_SCRIPT_SCRIPTMEMBERS_H
#define GUAR_SCRIPT_SCRIPTMEMBERS_H

#include <stdbool.h>
#include <stddef.h>

/* For the interpreter (ScriptContext.member, script/scriptvm.h). Without
 * room to keep them, a variable that's 0 whatever it's set to. */
void *scriptmembers_find(const char *id, const char *name, char type, bool global, char *why,
                         size_t why_size);

/* Before a script is got from the store and run: makes room for those whose
 * variables it names, as nothing loaded can go while it runs. */
void scriptmembers_make_room(void);

#endif

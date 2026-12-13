/*
 * consolecompile.h - a line typed in the console, compiled by OpenMW's own
 * script compiler (third_party/openmw/components/compiler), as OpenMW's
 * console compiles it (apps/openmw/mwgui/console.cpp): one line of MWScript
 * (an instruction, "set ... to ...", or an expression, whose value is
 * printed), with the selected object's script's variables, into a program
 * for the interpreter (script/scriptvm.h).
 *
 * The compiler asks the game what OpenMW's console's CompilerContext
 * answers: no new variables; a global's type; whether a name is an ID; the
 * type of another script's variable (ConsoleCompileGame).
 *
 * Memory: all of a line's C++ allocations go into the console arena
 * (script/consolearena.h) and go with it; the compiler's table of the
 * game's functions is made once at start-up, on the heap.
 */
#ifndef GUAR_SCRIPT_CONSOLECOMPILE_H
#define GUAR_SCRIPT_CONSOLECOMPILE_H

#include <stdbool.h>

#include "script/scriptvm.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ConsoleCompileGame {
    char (*global_type)(const char *name); /* 's', 'l', 'f' or ' ' */
    bool (*is_id)(const char *name);
    /* A variable of the script named id, or (*reference set) of the object
     * id's script: 's', 'l', 'f' or ' ' */
    char (*member_type)(const char *id, const char *name, bool *reference);
    void (*report)(const char *message); /* the compiler's errors and warnings */
} ConsoleCompileGame;

/* Makes the table of the game's functions (call outside the arena). */
void consolecompile_init(const ConsoleCompileGame *game);

/* Compiles one line, with the selected object's script's variables (names
 * NUL-separated, the shorts', longs', then floats'; NULL and zero counts
 * without one). Call inside consolearena_begin() and _end(): the program
 * lives in the arena. False if it doesn't compile (said through report). */
bool consolecompile_line(const char *line, const char *local_names, const int counts[3],
                         ScriptProgram *program);

#ifdef __cplusplus
}
#endif

#endif

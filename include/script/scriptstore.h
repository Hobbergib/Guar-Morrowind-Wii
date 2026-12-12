/*
 * scriptstore.h - compiled scripts from the pack (scripts/<id>.gsc,
 * docs/formats.md), loaded when first run and kept.
 *
 * Memory: the "scripts" arena (SCRIPTSTORE_ARENA, one block from the heap
 * at start-up; a script bigger than it isn't loaded). When it or the table of loaded scripts fills,
 * everything loaded is dropped and loading starts again, so a pointer from scriptstore_get() is
 * good until the next call (scripts don't yet run across frames; they will hold their own when
 * local scripts come).
 */
#ifndef GUAR_SCRIPT_SCRIPTSTORE_H
#define GUAR_SCRIPT_SCRIPTSTORE_H

#include "core/arena.h"
#include "script/scriptvm.h"

#define SCRIPTSTORE_ARENA (256 * 1024)
#define SCRIPTSTORE_MAX   128

typedef struct LoadedScript {
    char name[32];
    ScriptProgram program;
    int locals[3];           /* shorts, longs, floats */
    const char *local_names; /* NUL-separated: the shorts', the longs', the floats' */
} LoadedScript;

void scriptstore_init(void);

/* The script by its ID (any case), loading it if need be; NULL if the pack
 * has no such compiled script (it failed to compile, or doesn't exist). */
const LoadedScript *scriptstore_get(const char *name);

/* Index of a local variable by name and type ('s', 'l', 'f'), or -1. */
int scriptstore_local_index(const LoadedScript *script, char type, const char *name);

Arena *scriptstore_arena(void); /* for the debug overlay */

#endif

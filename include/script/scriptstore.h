/*
 * scriptstore.h - compiled scripts from the pack (scripts/<id>.gsc,
 * docs/formats.md), loaded when first run and kept.
 *
 * Memory: the "scripts" arena (SCRIPTSTORE_ARENA, one block from the heap
 * at start-up; a script bigger than it isn't loaded). When it or the table
 * of loaded scripts (SCRIPTSTORE_MAX) fills, everything loaded is dropped
 * and loading starts again (the log says so), so a pointer from
 * scriptstore_get() is good until the next call, or while a script runs
 * (scriptstore_lock: then a script that doesn't fit isn't loaded).
 * Loading reads the pack on the main thread.
 */
#ifndef GUAR_SCRIPT_SCRIPTSTORE_H
#define GUAR_SCRIPT_SCRIPTSTORE_H

#include "core/arena.h"
#include "script/scriptvm.h"

#define SCRIPTSTORE_ARENA (256 * 1024)
#define SCRIPTSTORE_MAX   256

typedef struct LoadedScript {
    char name[33]; /* an ID: up to 32 characters, as the ESM has them */
    ScriptProgram program;
    int locals[3];           /* shorts, longs, floats */
    const char *local_names; /* NUL-separated: the shorts', the longs', the floats' */
} LoadedScript;

void scriptstore_init(void);

/* The script by its ID (any case), loading it if need be; NULL if the pack
 * has no such compiled script (it failed to compile, or doesn't exist). */
const LoadedScript *scriptstore_get(const char *name);

/* Whether the pack has the compiled script, without loading it. */
bool scriptstore_exists(const char *name);

/* While locked (a script runs), nothing loaded is dropped. */
void scriptstore_lock(bool lock);
bool scriptstore_locked(void);

/* Unless locked: drops everything loaded if fewer than this many more
 * scripts, or bytes, would fit, so that many can load while locked (the
 * console's line). Pointers from scriptstore_get() go then. */
void scriptstore_reserve(int scripts, size_t bytes);

/* Index of a local variable by name and type ('s', 'l', 'f'), or -1. */
int scriptstore_local_index(const LoadedScript *script, char type, const char *name);

Arena *scriptstore_arena(void); /* for the debug overlay */

#endif

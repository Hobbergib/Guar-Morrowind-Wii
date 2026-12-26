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
 * Loading copies the script from the loaded cells' (script/scriptstage.h:
 * the cell loader read the scripts their objects run) or, failing that,
 * reads the pack on the main thread.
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

/* A compiled script that's in memory already (4-byte aligned), and stays
 * there: false if it isn't one. Its table of strings goes into the arena. */
bool scriptstore_parse(const void *file, size_t size, Arena *arena, LoadedScript *out);

/* Where scriptstore_get() looks before reading the pack: the file of a
 * script by its ID and hash (scriptlocals_hash), and its size, or NULL. It
 * stays where it is until the next frame at least: it's copied. */
typedef const void *(*ScriptSource)(const char *name, uint32_t hash, uint32_t *size);
void scriptstore_set_source(ScriptSource source);

/* The pack's name for a script's compiled file, "scripts/<id>.gsc" in
 * lower case; false if the ID is too long for one. */
bool scriptstore_path(const char *name, char *path, size_t size);

/* Scripts loaded since start-up: copied from the source, and read from the
 * pack on the main thread (mid-frame: what stutters). */
void scriptstore_counts(unsigned *copied, unsigned *read);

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

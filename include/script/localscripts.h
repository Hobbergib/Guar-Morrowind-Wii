/*
 * localscripts.h - the scripts of the objects in the active cells, run once
 * a frame as OpenMW's Engine::executeLocalScripts, then the global scripts
 * (script/globalscripts.h); then CellChanged turns false, and game time
 * moves on (world/globals.h) unless the console is open, as OpenMW's.
 *
 * As OpenMW's: an object's script runs every frame while its cell is
 * active (the interior, or the 3x3 around the player), disabled or not,
 * with the object's variables (kept when the cell unloads); a deleted
 * object's doesn't. A script that stops with an error doesn't run again
 * for that object (OpenMW's mInactive); one that isn't in the pack (it
 * failed to compile) never runs. Cells in the order of their slots, then
 * each cell's objects in OpenMW's order (by record type, then as the cell
 * lists them: the converter's). Nothing runs while the menu has the game
 * paused or a place is loading.
 *
 * The start scripts (pack/startscripts.txt: "main" and the game's start
 * scripts) start when the game does.
 *
 * Console: "scripts" lists the global scripts, what the objects' variables
 * take, and how long the scripts took (the last frame, and the longest
 * since the last "scripts"; the log has it too).
 *
 * Memory: the objects' variables (LOCALSCRIPTS_OBJECTS objects, and
 * LOCALSCRIPTS_DATA bytes of variables, shared with the global scripts')
 * and the global scripts' table (LOCALSCRIPTS_GLOBALS), from MEM2 once at
 * start-up.
 */
#ifndef GUAR_SCRIPT_LOCALSCRIPTS_H
#define GUAR_SCRIPT_LOCALSCRIPTS_H

#include <stdbool.h>
#include <stddef.h>

#include "script/scripttarget.h"

#define LOCALSCRIPTS_OBJECTS 8192
#define LOCALSCRIPTS_DATA    (256 * 1024)
#define LOCALSCRIPTS_GLOBALS 1024

/* Takes the memory and starts the start scripts. Call during start-up,
 * with the other MEM2 blocks, after the scripts (scriptstore_init). */
void localscripts_init(void);

/* Runs the scripts. Main loop, once a frame on the cell page, after
 * cellview_update(), unless the menu has the game paused. */
void localscripts_update(void);

/* An object in the active cells with this ID (any case), disabled or not
 * (not deleted), as OpenMW's searchPtr finds one: those with scripts are
 * looked at first, so when several objects have the ID, the one found may
 * not be OpenMW's. Its variables are left empty. */
bool localscripts_find(const char *id, ScriptTarget *out);

/* Where the object is now, if it's in the active cells. */
bool localscripts_find_ref(WorldRef ref, ScriptTarget *out);

/* The same with its own script's variables, as its script runs with, and
 * that script (NULL: it has none), until the next frame. */
struct LoadedScript;
bool localscripts_find_own(WorldRef ref, ScriptTarget *out, const struct LoadedScript **script);

/* A variable of the script on one of a cell's objects, by name, as OpenMW's
 * Locals::getIntVar: 0 if it has none. */
struct Cell;
int localscripts_variable(const struct Cell *cell, uint32_t ref, const char *name);

/* Starts a global script (StartScript, the start scripts), on target
 * (NULL: none). False, saying why in error, if the pack has no such
 * script or there's no room. One that can't load while a script runs (the
 * scripts arena is full) starts too: its variables are taken when it
 * first runs. */
bool localscripts_start_global(const char *name, const ScriptTarget *target, char *error,
                               size_t error_size);

#endif

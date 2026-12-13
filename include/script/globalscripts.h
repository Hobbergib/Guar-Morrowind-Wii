/*
 * globalscripts.h - the global scripts, as OpenMW's MWScript::GlobalScripts:
 * started by name (the start scripts when a game begins, StartScript
 * later), each with variables of its own, run once a frame after the local
 * scripts in the order of their names (any case), until they stop.
 *
 * As OpenMW's: starting one that's running does nothing; starting one
 * that stopped runs it again on the new target with its variables as they
 * were; stopping keeps it (and its variables). A run that fails stops it.
 * One started while the others run runs in the same pass if its name comes
 * later (std::map's order).
 *
 * Plain C with no libogc dependency, tested on a PC (tests/host/
 * test_globalscripts.c). The caller gives it its memory (script/
 * localscripts.c: MEM2 on the Wii); the variables come from
 * script/scriptlocals.h.
 */
#ifndef GUAR_SCRIPT_GLOBALSCRIPTS_H
#define GUAR_SCRIPT_GLOBALSCRIPTS_H

#include <stdbool.h>
#include <stddef.h>

#include "script/scripttarget.h"

typedef struct GlobalScript {
    char name[33]; /* an ID: up to 32 characters, as the ESM has them */
    bool running;
    bool locals_pending; /* started without its counts: no variables yet */
    ScriptTarget target; /* has_ref false: none; its locals are the script's own */
} GlobalScript;

/* Room for size / sizeof(GlobalScript) scripts. False if not one fits. */
bool globalscripts_init(void *memory, size_t size);

/* Forgets them all (a new game; their variables stay taken until the
 * locals are cleared too). */
void globalscripts_clear(void);

/* OpenMW's addScript, for a script with counts[3] variables (shorts,
 * longs, floats); target NULL: none. False if the table or the variables
 * are full. counts NULL: not known yet (the script couldn't load), so no
 * variables until globalscripts_take_locals(). */
bool globalscripts_add(const char *name, const int counts[3], const ScriptTarget *target);

/* A script started without its counts: its variables now (true if it has
 * them). False if the variables are full. */
bool globalscripts_take_locals(GlobalScript *g, const int counts[3]);

/* OpenMW's removeScript: stops it (kept). */
void globalscripts_remove(const char *name);

bool globalscripts_running(const char *name);

/* The script by name (any case), or NULL. Valid until the next add. */
GlobalScript *globalscripts_find(const char *name);

/* Runs each running script: run gets its name and a copy of its target
 * (the table may grow while it runs); false from run stops it. */
typedef bool (*GlobalScriptRun)(const char *name, ScriptTarget *target, void *user);
void globalscripts_run(GlobalScriptRun run, void *user);

int globalscripts_count(void);
int globalscripts_capacity(void);
GlobalScript *globalscripts_at(int index); /* in name order */

#endif

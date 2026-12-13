/*
 * scripttarget.h - what a script runs on: OpenMW's implicit reference (the
 * object a local script belongs to, or the one a global script was started
 * on) and the variables the run uses (the object's, or the global
 * script's own).
 *
 * Plain C with no libogc dependency.
 */
#ifndef GUAR_SCRIPT_SCRIPTTARGET_H
#define GUAR_SCRIPT_SCRIPTTARGET_H

#include <stdbool.h>

#include "script/scriptlocals.h"
#include "world/worldstate.h"

typedef struct ScriptTarget {
    bool has_ref;    /* an object (or the player); false: none (a global script on its own) */
    bool is_player;  /* the player */
    bool actor;      /* an NPC or a creature (they turn about Z only) */
    bool interior;   /* its cell is an interior */
    WorldRef ref;    /* its identity, for the world state (not the player's) */
    char object[33]; /* its ID (up to 32 characters) */
    const char
        *cell; /* its cell's name ("Exterior -2, -9" outside); this frame only; NULL: not known */
    float pos[3];       /* where it is (the player: the feet) */
    float rot[3];       /* how it's turned: radians about x, y, z, as DATA has it */
    float start_pos[3]; /* where its cell placed it (DATA) */
    float start_rot[3];
    float scale; /* XSCL, as SetScale left it */
    ScriptLocalsView locals;
} ScriptTarget;

#endif

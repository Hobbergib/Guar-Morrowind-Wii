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
    bool has_ref;       /* an object (or the player); false: none (a global script on its own) */
    bool is_player;     /* the player */
    WorldRef ref;       /* its identity, for the world state (not the player's) */
    char object[32];    /* its ID */
    float pos[3];       /* where it is (the player: the feet) */
    float rot[3];       /* how it's turned: radians about x, y, z, as DATA has it */
    float start_pos[3]; /* where its cell placed it (DATA) */
    float start_rot[3];
    ScriptLocalsView locals;
} ScriptTarget;

#endif

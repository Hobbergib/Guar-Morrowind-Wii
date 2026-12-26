#include <stdint.h>
#include <stdio.h>

#include "script/globalscripts.h"
#include "script/scriptids.h"
#include "script/scriptlocals.h"
#include "script/scriptmembers.h"
#include "script/scriptrun.h"
#include "script/scriptstore.h"

/* The script that's to run, and those it names: five others at most in the
 * game, and 7 KB the biggest. */
#define ROOM_SCRIPTS 8
#define ROOM_BYTES   (48 * 1024)

/* GlobalScripts::getLocals: one that hasn't been started has them too, and
 * keeps them for when it is. */
static bool of_global(const LoadedScript *script, ScriptLocalsView *out)
{
    GlobalScript *g = globalscripts_find(script->name);
    if (!g && globalscripts_add(script->name, script->locals, NULL)) {
        globalscripts_remove(script->name); /* there, but not running */
        g = globalscripts_find(script->name);
    }
    if (!g || !globalscripts_take_locals(g, script->locals))
        return false;
    *out = g->target.locals;
    return true;
}

static bool of_object(const LoadedScript *script, WorldRef ref, ScriptLocalsView *out)
{
    const ScriptInstance *instance =
        scriptlocals_get(ref.number, ref.file, script->name, script->locals);
    if (instance)
        scriptlocals_view(instance, out);
    return instance != NULL;
}

/* The script of the first object with an ID; NULL: none, for the reason in
 * why. */
static const char *script_of(const char *id, WorldRef *ref, char *why, size_t why_size)
{
    ScriptTarget t;
    if (!scriptrun_find(id, &t)) {
        snprintf(why, why_size, "failed to find an instance of object '%s'", id);
        return NULL;
    }
    bool is_script = false;
    const char *script = t.is_player ? NULL : scriptids_script(t.object, &is_script);
    if (!script || is_script) {
        snprintf(why, why_size, "%s has no script", t.object);
        return NULL;
    }
    *ref = t.ref;
    return script;
}

void *scriptmembers_find(const char *id, const char *name, char type, bool global, char *why,
                         size_t why_size)
{
    static int32_t nothing; /* as wide as any of them */
    nothing = 0;
    WorldRef ref = { 0, 0 };
    const char *script_id = global ? id : script_of(id, &ref, why, why_size);
    if (!script_id)
        return NULL;
    const LoadedScript *script = scriptstore_get(script_id);
    if (!script) {
        if (scriptstore_exists(script_id))
            return &nothing;
        snprintf(why, why_size, "there's no script %s", script_id);
        return NULL;
    }
    const int i = scriptstore_local_index(script, type, name);
    if (i < 0) {
        snprintf(why, why_size, "Failed to access %s member variable %s in script %s",
                 type == 's'   ? "short"
                 : type == 'l' ? "long"
                               : "float",
                 name, script->name);
        return NULL;
    }
    ScriptLocalsView own;
    if (!(global ? of_global(script, &own) : of_object(script, ref, &own)))
        return &nothing;
    return type == 's'   ? (void *)&own.shorts[i]
           : type == 'l' ? (void *)&own.longs[i]
                         : &own.floats[i];
}

const LoadedScript *scriptmembers_own(ScriptTarget *who)
{
    bool is_script = false;
    const char *id = who->is_player ? NULL : scriptids_script(who->object, &is_script);
    const LoadedScript *script = id && !is_script ? scriptstore_get(id) : NULL;
    return script && of_object(script, who->ref, &who->locals) ? script : NULL;
}

void scriptmembers_make_room(void)
{
    scriptstore_reserve(ROOM_SCRIPTS, ROOM_BYTES);
}

#include <ogc/lwp_watchdog.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "core/console.h"
#include "core/log.h"
#include "core/mem2.h"
#include "scene/cellpick.h"
#include "script/consolearena.h"
#include "script/consolecompile.h"
#include "script/consolescript.h"
#include "script/localscripts.h"
#include "script/scriptids.h"
#include "script/scriptrun.h"
#include "script/scriptstore.h"
#include "world/globals.h"

/* What a line may load while it compiles: the selected object's script
 * and a few whose variables it names (64 KB: a quarter of the scripts
 * arena, room for several big scripts). */
#define CONSOLE_SCRIPTS      8
#define CONSOLE_SCRIPT_BYTES (64 * 1024)

static bool s_ready;

/* ---- what the compiler asks (MWScript::CompilerContext, Type_Console) ---- */

static char global_type(const char *name)
{
    return globals_type(name);
}

static bool is_id(const char *name)
{
    return scriptids_has(name);
}

static char member_type(const char *id, const char *name, bool *reference)
{
    bool is_script = false;
    const char *script = scriptids_script(id, &is_script);
    *reference = !is_script;
    const LoadedScript *loaded = script ? scriptstore_get(script) : NULL;
    if (!loaded)
        return ' ';
    static const char k_types[3] = { 's', 'l', 'f' };
    for (int t = 0; t < 3; t++)
        if (scriptstore_local_index(loaded, k_types[t], name) >= 0)
            return k_types[t];
    return ' ';
}

/* To the console, as OpenMW's console prints it, and to the log. */
static void report(const char *message)
{
    console_print(message);
    log_quiet("console", "%s", message);
}

static const ConsoleCompileGame k_game = { global_type, is_id, member_type, report };

void consolescript_init(void)
{
    void *arena = mem2_take(CONSOLEARENA_SIZE, "console arena");
    consolearena_init(arena, arena ? CONSOLEARENA_SIZE : 0);
    consolecompile_init(&k_game);
    /* A first line or two on the heap, so whatever the C++ library makes
     * once, when first needed, is made where it can stay. */
    static const char *const k_warm_up[] = { "1 + 2", "player->GetPos x" };
    for (size_t i = 0; i < sizeof k_warm_up / sizeof k_warm_up[0]; i++) {
        int none[3] = { 0, 0, 0 };
        ScriptProgram program;
        consolecompile_line(k_warm_up[i], NULL, none, &program);
    }
    s_ready = arena != NULL;
    console_set_fallback(consolescript_run);
}

/* The selected object as the line's target, with its script's variables. */
static const LoadedScript *selected(ScriptTarget *target)
{
    memset(target, 0, sizeof *target);
    WorldRef ref;
    if (!cellpick_selected(&ref) || !localscripts_find_ref(ref, target)) {
        memset(target, 0, sizeof *target);
        return NULL;
    }
    bool is_script = false;
    const char *script = scriptids_script(target->object, &is_script);
    const LoadedScript *loaded = script && !is_script ? scriptstore_get(script) : NULL;
    if (!loaded)
        return NULL;
    ScriptInstance *instance = scriptlocals_get(ref.number, ref.file, script, loaded->locals);
    if (instance)
        scriptlocals_view(instance, &target->locals);
    return loaded;
}

void consolescript_run(const char *line)
{
    log_quiet("console", "> %s", line);
    if (!s_ready) {
        report("The console can't run scripts: no memory for its compiler");
        return;
    }
    ScriptTarget target;
    /* Room for the selected object's script, and those whose variables the
     * line names (member_type), to load while it compiles: nothing loaded
     * can go then. */
    scriptstore_reserve(CONSOLE_SCRIPTS, CONSOLE_SCRIPT_BYTES);
    scriptstore_lock(true); /* the selected script's names stay while the line compiles */
    const LoadedScript *script = selected(&target);
    int none[3] = { 0, 0, 0 };
    u64 start = gettime();
    consolearena_begin();
    ScriptProgram program;
    bool ok = consolecompile_line(line, script ? script->local_names : NULL,
                                  script ? script->locals : none, &program);
    u32 compile_us = (u32)ticks_to_microsecs(gettime() - start);
    if (ok) {
        char error[192];
        if (!scriptrun_line(&program, &target, error, sizeof error)) {
            /* OpenMW: "Error: " and the exception's text */
            static const char k_stopped[] = "the line stopped: ", k_at[] = "the line stopped at ";
            const char *why = strncmp(error, k_stopped, sizeof k_stopped - 1) == 0
                                  ? error + sizeof k_stopped - 1
                              : strncmp(error, k_at, sizeof k_at - 1) == 0 ? error + sizeof k_at - 1
                                                                           : error;
            char message[220];
            snprintf(message, sizeof message, "Error: %s", why);
            report(message);
        }
    }
    consolearena_end();
    scriptstore_lock(false);
    log_quiet("console", "compiled in %.2f ms with %u KB of the console arena (at most %u)",
              compile_us / 1000.0, (unsigned)((consolearena_last_peak() + 1023) / 1024),
              (unsigned)((consolearena_peak() + 1023) / 1024));
}

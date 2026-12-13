#include <ogc/lwp_watchdog.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "core/arena.h"
#include "core/console.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "core/mem2.h"
#include "core/pack.h"
#include "scene/cellpick.h"
#include "script/consolearena.h"
#include "script/consolecompile.h"
#include "script/consolescript.h"
#include "script/localscripts.h"
#include "script/scriptrun.h"
#include "script/scriptstore.h"
#include "world/globals.h"

#define SCRIPT_IDS_NAME "pack/scriptids.bin"
#define IDS_HEADER      16
#define IDS_ENTRY       12
#define IDS_NO_SCRIPT   0x7FFFFFFFu
#define IDS_IS_SCRIPT   0x80000000u
/* What a line may load while it compiles: the selected object's script
 * and a few whose variables it names (64 KB: a quarter of the scripts
 * arena, room for several big scripts). */
#define CONSOLE_SCRIPTS      8
#define CONSOLE_SCRIPT_BYTES (64 * 1024)

static const u8 *s_ids; /* pack/scriptids.bin, as the converter wrote it */
static u32 s_id_count;
static const char *s_id_names;
static u32 s_id_names_size;
static bool s_ready;

static u32 be32(const u8 *p)
{
    return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}

static u64 id_hash_at(u32 i)
{
    const u8 *p = s_ids + IDS_HEADER + IDS_ENTRY * i;
    return (u64)be32(p) << 32 | be32(p + 4);
}

/* The ID's entry, or -1: a binary search by hash (pack_hash, as the
 * converter's id_hash). */
static int find_id(const char *name)
{
    u64 h = pack_hash(name);
    int lo = 0, hi = (int)s_id_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        u64 at = id_hash_at((u32)mid);
        if (at == h)
            return mid;
        if (at < h)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

/* The script an ID names: itself if it's a script, else its object's. */
static const char *script_of(const char *id, bool *is_script)
{
    int i = find_id(id);
    if (i < 0)
        return NULL;
    u32 v = be32(s_ids + IDS_HEADER + IDS_ENTRY * (u32)i + 8);
    *is_script = v & IDS_IS_SCRIPT;
    u32 at = v & ~IDS_IS_SCRIPT;
    if (v == IDS_NO_SCRIPT || at >= s_id_names_size)
        return NULL;
    return s_id_names + at;
}

static void load_ids(void)
{
    u32 size = gamedata_size(SCRIPT_IDS_NAME);
    if (size < IDS_HEADER) {
        log_info("console", "no %s in the pack: the console knows no IDs (build it again)",
                 SCRIPT_IDS_NAME);
        return;
    }
    void *memory = mem2_take(size + 64, "script IDs");
    if (!memory)
        return;
    Arena arena;
    arena_init(&arena, "script IDs", memory, size + 64);
    const u8 *file = gamedata_load(SCRIPT_IDS_NAME, &arena, NULL);
    if (!file || memcmp(file, "GSID", 4) != 0 || be32(file + 4) >> 16 != 1) {
        log_warn("console", "%s isn't a list of IDs this version reads", SCRIPT_IDS_NAME);
        return;
    }
    u32 count = be32(file + 8), names = be32(file + 12);
    if (count > (size - IDS_HEADER) / IDS_ENTRY || names != size - IDS_HEADER - IDS_ENTRY * count) {
        log_warn("console", "%s is damaged", SCRIPT_IDS_NAME);
        return;
    }
    s_ids = file;
    s_id_count = count;
    s_id_names = (const char *)file + IDS_HEADER + IDS_ENTRY * count;
    s_id_names_size = names;
    log_info("console", "%u IDs for the console's scripts (%u KB)", (unsigned)count,
             (unsigned)(size / 1024));
}

/* ---- what the compiler asks (MWScript::CompilerContext, Type_Console) ---- */

static char global_type(const char *name)
{
    return globals_type(name);
}

static bool is_id(const char *name)
{
    return find_id(name) >= 0;
}

static char member_type(const char *id, const char *name, bool *reference)
{
    bool is_script = false;
    const char *script = script_of(id, &is_script);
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
    load_ids();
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
    const char *script = script_of(target->object, &is_script);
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

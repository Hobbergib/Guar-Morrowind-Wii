#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <ogc/lwp_watchdog.h>

#include "core/console.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "core/mem2.h"
#include "gfx/video.h"
#include "scene/cellview.h"
#include "scene/gcl.h"
#include "script/globalscripts.h"
#include "script/localscripts.h"
#include "script/scriptnames.h"
#include "script/scriptrun.h"
#include "world/cellslots.h"
#include "world/globals.h"

#define START_SCRIPTS_NAME "pack/startscripts.txt"
#define FUNCTIONS_NAME     "pack/functions.txt"
#define WARNED_MAX         128 /* scripts warned about once */

static bool s_ready;
static bool s_warned_full;
static u32 s_warned[WARNED_MAX]; /* hashes of the missing scripts warned about */
static int s_warned_count;
static u32 s_last_objects; /* objects whose scripts ran last frame */
static u32 s_last_us;      /* how long all scripts took last frame */
static u32 s_peak_us;      /* the longest since the scripts command last showed it */

static void cmd_scripts(int argc, char **argv);

/* Says once per script that it isn't in the pack. */
static void warn_missing(const char *script, const char *object)
{
    u32 hash = scriptlocals_hash(script);
    for (int i = 0; i < s_warned_count; i++)
        if (s_warned[i] == hash)
            return;
    if (s_warned_count < WARNED_MAX)
        s_warned[s_warned_count++] = hash;
    log_warn("script", "%s (on %s and objects like it) isn't in the pack: it failed to compile",
             script, object);
}

static void warn_full(void)
{
    if (s_warned_full)
        return;
    s_warned_full = true;
    console_printf("Scripts: no room for more objects' variables (%u objects, %u KB)",
                   (unsigned)scriptlocals_count(), (unsigned)(scriptlocals_bytes_total() / 1024));
    log_warn("script",
             "no room for more objects' variables (%u objects, %u of %u KB): their "
             "scripts don't run",
             (unsigned)scriptlocals_count(), (unsigned)(scriptlocals_bytes_used() / 1024),
             (unsigned)(scriptlocals_bytes_total() / 1024));
}

static void start_scripts(void)
{
    char *text = gamedata_load_text(START_SCRIPTS_NAME, NULL);
    if (!text) {
        log_info("script", "no %s in the pack: no start scripts", START_SCRIPTS_NAME);
        return;
    }
    int started = 0;
    for (char *line = strtok(text, "\n"); line; line = strtok(NULL, "\n")) {
        char error[160];
        /* OpenMW's addStartup: a missing one is logged, the others start. */
        if (localscripts_start_global(line, NULL, error, sizeof error))
            started++;
        else
            log_warn("script", "start script: %s", error);
    }
    free(text);
    log_info("script", "%d start scripts running", started);
}

void localscripts_init(void)
{
    size_t table = scriptlocals_table_size(LOCALSCRIPTS_OBJECTS);
    size_t globals = sizeof(GlobalScript) * LOCALSCRIPTS_GLOBALS;
    size_t size = table + LOCALSCRIPTS_DATA + globals;
    u8 *memory = mem2_take((u32)size, "script variables");
    s_ready = memory &&
              scriptlocals_init(memory, table + LOCALSCRIPTS_DATA, LOCALSCRIPTS_OBJECTS) &&
              globalscripts_init(memory + table + LOCALSCRIPTS_DATA, globals);
    console_add_command("scripts", "scripts           the global scripts, and objects' variables",
                        cmd_scripts);
    if (!scriptnames_load(gamedata_load_text(FUNCTIONS_NAME, NULL)))
        log_info("script", "no %s in the pack: missing functions are named by number",
                 FUNCTIONS_NAME);
    if (!s_ready)
        return;
    log_info("script", "room for %d objects' variables and %d global scripts", LOCALSCRIPTS_OBJECTS,
             LOCALSCRIPTS_GLOBALS);
    start_scripts();
}

/* Where an object is now: its world-state placement if it moved, else
 * where the cell placed it. */
static void position_of(const Cell *c, const GclScripted *s, const WorldChange *change,
                        float pos[3])
{
    if (change && (change->flags & WS_MOVED)) {
        memcpy(pos, change->placement.pos, sizeof change->placement.pos);
    } else if (s->ref != GCL_NO_REF) {
        WorldPlacement p;
        cell_ref_placement(c, s->ref, &p);
        memcpy(pos, p.pos, sizeof p.pos);
    } else {
        memcpy(pos, s->pos, sizeof s->pos);
    }
}

static void target_of(const Cell *c, const GclScripted *s, const WorldChange *change,
                      ScriptTarget *out)
{
    memset(out, 0, sizeof *out);
    out->has_ref = true;
    out->ref = (WorldRef){ s->number, s->file };
    snprintf(out->object, sizeof out->object, "%s", cell_string(c, s->object));
    position_of(c, s, change, out->pos);
}

static void run_object(const Cell *c, const GclScripted *s)
{
    WorldRef ref = { s->number, s->file };
    const WorldChange *change = worldstate_find(ref);
    if (change && (change->flags & WS_DELETED))
        return;
    const char *name = cell_string(c, s->script);
    const LoadedScript *script = scriptstore_get(name);
    int none[3] = { 0, 0, 0 };
    ScriptInstance *instance =
        scriptlocals_get(ref.number, ref.file, name, script ? script->locals : none);
    if (!instance) {
        warn_full();
        return;
    }
    if (instance->flags & SCRIPTLOCALS_INACTIVE)
        return;
    if (!script) {
        instance->flags |= SCRIPTLOCALS_INACTIVE;
        warn_missing(name, cell_string(c, s->object));
        return;
    }
    ScriptTarget target;
    target_of(c, s, change, &target);
    scriptlocals_view(instance, &target.locals);
    char error[192];
    if (!scriptrun_run(script, &target, error, sizeof error)) {
        /* OpenMW: "Execution of script ... failed", and not again for it. */
        instance->flags |= SCRIPTLOCALS_INACTIVE;
        log_warn("script", "%s on %s: %s", name, target.object, error);
        console_printf("%s on %s: %s", name, target.object, error);
    }
}

static bool run_global(const char *name, ScriptTarget *target, void *user)
{
    (void)user;
    const LoadedScript *script = scriptstore_get(name);
    if (!script)
        return false;
    /* Its target, where it is now. */
    if (target->has_ref) {
        ScriptTarget now;
        bool found = target->is_player ? (scriptrun_player(&now), true)
                                       : localscripts_find_ref(target->ref, &now);
        if (found)
            memcpy(target->pos, now.pos, sizeof now.pos);
    }
    char error[192];
    if (scriptrun_run(script, target, error, sizeof error))
        return true;
    log_warn("script", "global script %s", error);
    console_printf("global script %s", error);
    return false;
}

void localscripts_update(void)
{
    if (!s_ready || !cellview_in_world())
        return;
    u64 start = gettime();
    CellSlot *cells[CELLSLOTS_SLOTS];
    int n = cellview_active_cells(cells, CELLSLOTS_SLOTS);
    s_last_objects = 0;
    for (int i = 0; i < n; i++) {
        const Cell *c = &cells[i]->cell;
        for (u32 k = 0; k < c->scripted_count; k++)
            run_object(c, &c->scripted[k]);
        s_last_objects += c->scripted_count;
    }
    globalscripts_run(run_global, NULL);
    cellview_mark_cell_unchanged();
    /* Engine::frame: then game time moves on, unless paused (the console) */
    if (!console_is_open())
        globals_advance_time(fminf(video_elapsed_seconds(), 0.2f));
    s_last_us = (u32)ticks_to_microsecs(gettime() - start);
    if (s_last_us > s_peak_us)
        s_peak_us = s_last_us;
}

static bool deleted(WorldRef ref)
{
    const WorldChange *change = worldstate_find(ref);
    return change && (change->flags & WS_DELETED);
}

bool localscripts_find(const char *id, ScriptTarget *out)
{
    CellSlot *cells[CELLSLOTS_SLOTS];
    int n = cellview_active_cells(cells, CELLSLOTS_SLOTS);
    for (int i = 0; i < n; i++) {
        const Cell *c = &cells[i]->cell;
        for (u32 k = 0; k < c->scripted_count; k++) {
            const GclScripted *s = &c->scripted[k];
            WorldRef ref = { s->number, s->file };
            if (strcasecmp(cell_string(c, s->object), id) == 0 && !deleted(ref)) {
                target_of(c, s, worldstate_find(ref), out);
                return true;
            }
        }
    }
    u32 hash = scriptlocals_hash(id);
    for (int i = 0; i < n; i++) {
        const Cell *c = &cells[i]->cell;
        if (!c->ref_names)
            continue;
        for (u32 r = 0; r < c->ref_count; r++) {
            if (c->ref_names[r].hash != hash ||
                strcasecmp(cell_string(c, c->ref_names[r].name), id) != 0)
                continue;
            WorldRef ref = { c->ref_ids[r].number, c->ref_ids[r].file };
            if (deleted(ref))
                continue;
            memset(out, 0, sizeof *out);
            out->has_ref = true;
            out->ref = ref;
            snprintf(out->object, sizeof out->object, "%s", cell_string(c, c->ref_names[r].name));
            WorldPlacement p;
            cell_ref_placement(c, r, &p);
            memcpy(out->pos, p.pos, sizeof p.pos);
            return true;
        }
    }
    return false;
}

bool localscripts_find_ref(WorldRef ref, ScriptTarget *out)
{
    CellSlot *cells[CELLSLOTS_SLOTS];
    int n = cellview_active_cells(cells, CELLSLOTS_SLOTS);
    for (int i = 0; i < n; i++) {
        const Cell *c = &cells[i]->cell;
        for (u32 k = 0; k < c->scripted_count; k++) {
            const GclScripted *s = &c->scripted[k];
            if (s->number == ref.number && s->file == ref.file) {
                target_of(c, s, worldstate_find(ref), out);
                return true;
            }
        }
        for (u32 r = 0; r < c->ref_count; r++) {
            if (c->ref_ids[r].number != ref.number || c->ref_ids[r].file != ref.file)
                continue;
            memset(out, 0, sizeof *out);
            out->has_ref = true;
            out->ref = ref;
            if (c->ref_names)
                snprintf(out->object, sizeof out->object, "%s",
                         cell_string(c, c->ref_names[r].name));
            WorldPlacement p;
            cell_ref_placement(c, r, &p);
            memcpy(out->pos, p.pos, sizeof p.pos);
            return true;
        }
    }
    return false;
}

bool localscripts_start_global(const char *name, const ScriptTarget *target, char *error,
                               size_t error_size)
{
    const LoadedScript *script = scriptstore_get(name);
    if (!script) {
        snprintf(error, error_size,
                 scriptstore_exists(name) ? "no room to load %s while a script runs"
                                          : "no compiled script %s in the pack",
                 name);
        return false;
    }
    if (!s_ready || !globalscripts_add(script->name, script->locals, target)) {
        snprintf(error, error_size, "no room to start %s (%d global scripts; variables %u KB)",
                 name, globalscripts_count(), (unsigned)(scriptlocals_bytes_total() / 1024));
        return false;
    }
    return true;
}

static void cmd_scripts(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    int running = 0;
    for (int i = 0; i < globalscripts_count(); i++) {
        const GlobalScript *g = globalscripts_at(i);
        running += g->running;
        console_printf("  %s%s%s%s", g->name, g->running ? "" : " (stopped)",
                       g->target.has_ref ? " on " : "", g->target.has_ref ? g->target.object : "");
    }
    console_printf("%d global scripts, %d running; %u objects' variables, %u of %u KB",
                   globalscripts_count(), running, (unsigned)scriptlocals_count(),
                   (unsigned)(scriptlocals_bytes_used() / 1024),
                   (unsigned)(scriptlocals_bytes_total() / 1024));
    console_printf("last frame: %u objects' scripts, all scripts %.2f ms (at most %.2f since "
                   "this was last shown)",
                   (unsigned)s_last_objects, s_last_us / 1000.0, s_peak_us / 1000.0);
    log_info("script", "%u objects' scripts, %.2f ms (at most %.2f); %d global scripts running",
             (unsigned)s_last_objects, s_last_us / 1000.0, s_peak_us / 1000.0, running);
    s_peak_us = 0;
    /* What to do next: the functions Guar doesn't have that stopped scripts. */
    ScriptMissing missing[10];
    int n = scriptnames_missing(missing, 10);
    if (n == 0)
        return;
    char line[512]; /* the console wraps it */
    int used = snprintf(line, sizeof line, "missing functions that stopped scripts:");
    for (int i = 0; i < n && used < (int)sizeof line; i++) {
        const char *name = scriptnames_find(missing[i].segment, missing[i].opcode);
        char number[24];
        snprintf(number, sizeof number, "0x%x", (unsigned)missing[i].opcode);
        used += snprintf(line + used, sizeof line - (size_t)used, " %s %u%s", name ? name : number,
                         (unsigned)missing[i].count, i + 1 < n ? "," : "");
    }
    console_print(line);
    log_info("script", "%s", line);
}

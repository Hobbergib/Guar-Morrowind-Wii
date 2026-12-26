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
#include "scene/actors.h"
#include "scene/cellview.h"
#include "scene/gcl.h"
#include "script/farrefs.h"
#include "script/globalscripts.h"
#include "script/localscripts.h"
#include "script/scriptmembers.h"
#include "script/scriptnames.h"
#include "script/scriptrun.h"
#include "script/scriptstore.h"
#include "ui/guimode.h"
#include "world/cellslots.h"
#include "world/globals.h"

#define START_SCRIPTS_NAME "pack/startscripts.txt"
#define STARTED_NAME       "pack/startedscripts.txt" /* what the start scripts start */
#define FAR_REFS_NAME      "pack/farrefs.bin"
#define FUNCTIONS_NAME     "pack/functions.txt"
#define WARNED_MAX         128 /* scripts warned about once */

static bool s_ready;
static unsigned s_read_at_start; /* scripts read before play began */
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

/* The scripts the start scripts start, read now: they start them in the
 * first frame, which would read them from the drive one by one. */
static void load_started_scripts(void)
{
    char *text = gamedata_size(STARTED_NAME) ? gamedata_load_text(STARTED_NAME, NULL) : NULL;
    int loaded = 0;
    for (char *line = text ? strtok(text, "\n") : NULL; line; line = strtok(NULL, "\n"))
        loaded += scriptstore_get(line) != NULL;
    free(text);
    unsigned copied;
    scriptstore_counts(&copied, &s_read_at_start);
    if (loaded)
        log_info("script", "%d scripts they start read with them", loaded);
}

/* The objects scripts name, wherever they are (script/farrefs.h): MEM2,
 * once. */
static void load_far_refs(void)
{
    u32 size = gamedata_size(FAR_REFS_NAME);
    if (size == 0) {
        log_info("script", "no %s in the pack: scripts find objects in the active cells only",
                 FAR_REFS_NAME);
        return;
    }
    /* MEM2 is taken for good: a block whose file fails stays taken (a few
     * hundred KB at most, once), and the log says so. */
    void *memory = mem2_take(size + 64, "far references");
    if (!memory)
        return;
    Arena arena;
    arena_init(&arena, "far references", memory, size + 64);
    const void *file = gamedata_load(FAR_REFS_NAME, &arena, NULL);
    if (!file) {
        log_warn("script", "%s couldn't be read (%u KB of MEM2 left unused)", FAR_REFS_NAME,
                 (unsigned)((size + 64) / 1024));
        return;
    }
    if (!farrefs_use(file, size)) {
        log_warn("script",
                 "%s isn't one this version reads, or is damaged: build the pack again (%u KB "
                 "of MEM2 left unused)",
                 FAR_REFS_NAME, (unsigned)((size + 64) / 1024));
        return;
    }
    log_info("script", "%u objects scripts name, for finding them in any cell (%u KB)",
             farrefs_count(), (unsigned)(size / 1024));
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
    scriptstore_set_source(cellslots_find_script); /* read with their cells */
    load_far_refs();
    if (!scriptnames_load(gamedata_load_text(FUNCTIONS_NAME, NULL)))
        log_info("script", "no %s in the pack: missing functions are named by number",
                 FUNCTIONS_NAME);
    if (!s_ready)
        return;
    log_info("script", "room for %d objects' variables and %d global scripts", LOCALSCRIPTS_OBJECTS,
             LOCALSCRIPTS_GLOBALS);
    start_scripts();
    load_started_scripts();
}

/* A scripted object: where its cell placed it (DATA, exactly), and where
 * it is now (its world-state placement if it moved). */
static void target_of(const CellSlot *slot, const GclScripted *s, const WorldChange *change,
                      ScriptTarget *out)
{
    const Cell *c = &slot->cell;
    memset(out, 0, sizeof *out);
    out->cell = slot->label;
    out->has_ref = true;
    out->ref = (WorldRef){ s->number, s->file };
    snprintf(out->object, sizeof out->object, "%s", cell_string(c, s->object));
    memcpy(out->start_pos, s->pos, sizeof s->pos);
    memcpy(out->start_rot, s->rot, sizeof s->rot);
    bool moved = change && (change->flags & WS_MOVED);
    memcpy(out->pos, moved ? change->placement.pos : s->pos, sizeof out->pos);
    memcpy(out->rot, moved ? change->placement.rot : s->rot, sizeof out->rot);
    out->scale = moved ? change->placement.scale : s->scale;
    WorldPlacement now; /* a creature or NPC, where it has walked to */
    if (s->ref != GCL_NO_REF && actors_placement(c, s->ref, &now)) {
        memcpy(out->pos, now.pos, sizeof out->pos);
        memcpy(out->rot, now.rot, sizeof out->rot);
        out->scale = now.scale;
    }
    out->actor = s->flags & GCL_REF_ACTOR;
    out->interior = cell_is_interior(c);
}

/* A placed object without a script: as its cell file has it (the turn
 * worked back from its matrix), and where it is now. */
static void target_of_ref(const CellSlot *slot, u32 r, WorldRef ref, ScriptTarget *out)
{
    const Cell *c = &slot->cell;
    memset(out, 0, sizeof *out);
    out->cell = slot->label;
    out->has_ref = true;
    out->ref = ref;
    if (c->ref_names)
        snprintf(out->object, sizeof out->object, "%s", cell_string(c, c->ref_names[r].name));
    WorldPlacement p;
    cell_ref_file_placement(c, r, &p);
    memcpy(out->start_pos, p.pos, sizeof p.pos);
    memcpy(out->start_rot, p.rot, sizeof p.rot);
    cell_ref_placement(c, r, &p);
    memcpy(out->pos, p.pos, sizeof p.pos);
    memcpy(out->rot, p.rot, sizeof p.rot);
    out->scale = p.scale;
    out->actor = c->ref_ids[r].flags & GCL_REF_ACTOR;
    out->interior = cell_is_interior(c);
}

/* Not in this cell any more: deleted, or moved to another one. */
static bool gone(const Cell *c, const WorldChange *change)
{
    return change && (change->flags & (c->stray ? WS_DELETED : WS_GONE));
}

static void run_object(const CellSlot *slot, const GclScripted *s)
{
    const Cell *c = &slot->cell;
    WorldRef ref = { s->number, s->file };
    const WorldChange *change = worldstate_find(ref);
    if (gone(c, change))
        return; /* OpenMW: no longer among the active cells' scripts */
    const char *name = cell_string(c, s->script);
    scriptmembers_make_room();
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
    target_of(slot, s, change, &target);
    scriptlocals_view(instance, &target.locals);
    char error[192];
    if (!scriptrun_run(script, &target, error, sizeof error)) {
        /* OpenMW: "Execution of script ... failed", and not again for it. */
        instance->flags |= SCRIPTLOCALS_INACTIVE;
        log_warn("script", "%s on %s: %s", name, target.object, error); /* on the console too */
    }
}

int localscripts_variable(const Cell *c, u32 ref, const char *name)
{
    for (u32 k = 0; k < c->scripted_count; k++) {
        const GclScripted *s = &c->scripted[k];
        if (s->ref != ref)
            continue;
        const char *id = cell_string(c, s->script);
        const LoadedScript *script = scriptstore_get(id);
        const ScriptInstance *instance =
            script ? scriptlocals_get(s->number, s->file, id, script->locals) : NULL;
        if (!instance)
            return 0;
        ScriptLocalsView own;
        scriptlocals_view(instance, &own);
        int i = scriptstore_local_index(script, 's', name);
        if (i >= 0)
            return own.shorts[i];
        i = scriptstore_local_index(script, 'l', name);
        if (i >= 0)
            return own.longs[i];
        i = scriptstore_local_index(script, 'f', name);
        return i >= 0 ? (int)own.floats[i] : 0;
    }
    return 0;
}

static bool run_global(const char *name, ScriptTarget *target, void *user)
{
    (void)user;
    scriptmembers_make_room();
    const LoadedScript *script = scriptstore_get(name);
    if (!script)
        return false;
    /* Started while it couldn't load: its variables, now they're known. */
    GlobalScript *g = globalscripts_find(name);
    if (g && g->locals_pending) {
        if (!globalscripts_take_locals(g, script->locals)) {
            warn_full();
            return false;
        }
        target->locals = g->target.locals;
    }
    /* Its target, where it is now. */
    if (target->has_ref) {
        ScriptTarget now;
        bool found = target->is_player ? (scriptrun_player(&now), true)
                                       : localscripts_find_ref(target->ref, &now);
        if (found) { /* all but its variables, which are the script's */
            ScriptLocalsView locals = target->locals;
            *target = now;
            target->locals = locals;
        } else {                 /* its cell isn't loaded, or it left it: where, if it moved */
            target->cell = NULL; /* the slot's name is another cell's by now */
            const WorldChange *change = target->is_player ? NULL : worldstate_find(target->ref);
            if (change && (change->flags & WS_MOVED)) {
                memcpy(target->pos, change->placement.pos, sizeof target->pos);
                memcpy(target->rot, change->placement.rot, sizeof target->rot);
                target->scale = change->placement.scale;
            }
        }
    }
    char error[192];
    if (scriptrun_run(script, target, error, sizeof error))
        return true;
    log_warn("script", "global script %s", error); /* on the console too */
    return false;
}

void localscripts_update(void)
{
    if (!cellview_in_world())
        return;
    u64 start = gettime();
    s_last_objects = 0;
    if (s_ready) { /* else no memory for their variables: time still goes on */
        CellSlot *cells[CELLSLOTS_ACTIVE];
        int n = cellview_active_cells(cells, CELLSLOTS_ACTIVE);
        for (int i = 0; i < n; i++) {
            const Cell *c = &cells[i]->cell;
            for (u32 k = 0; k < c->scripted_count; k++)
                run_object(cells[i], &c->scripted[k]);
            s_last_objects += c->scripted_count;
        }
        globalscripts_run(run_global, NULL);
    }
    cellview_mark_cell_unchanged();
    /* Engine::frame: then game time moves on, unless paused (the console, or
     * a window: isGuiMode) */
    if (!console_is_open() && !guimode_window())
        globals_advance_time(fminf(video_elapsed_seconds(), 0.2f));
    s_last_us = (u32)ticks_to_microsecs(gettime() - start);
    if (s_last_us > s_peak_us)
        s_peak_us = s_last_us;
}

bool localscripts_find(const char *id, ScriptTarget *out)
{
    CellSlot *cells[CELLSLOTS_ACTIVE];
    int n = cellview_active_cells(cells, CELLSLOTS_ACTIVE);
    for (int i = 0; i < n; i++) {
        const Cell *c = &cells[i]->cell;
        for (u32 k = 0; k < c->scripted_count; k++) {
            const GclScripted *s = &c->scripted[k];
            WorldRef ref = { s->number, s->file };
            if (strcasecmp(cell_string(c, s->object), id) != 0)
                continue;
            const WorldChange *change = worldstate_find(ref);
            if (gone(c, change))
                continue;
            target_of(cells[i], s, change, out);
            return true;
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
            if (gone(c, worldstate_find(ref)))
                continue;
            target_of_ref(cells[i], r, ref, out);
            return true;
        }
    }
    return false;
}

bool localscripts_find_ref(WorldRef ref, ScriptTarget *out)
{
    const WorldChange *change = worldstate_find(ref);
    CellSlot *cells[CELLSLOTS_ACTIVE];
    int n = cellview_active_cells(cells, CELLSLOTS_ACTIVE);
    for (int i = 0; i < n; i++) {
        const Cell *c = &cells[i]->cell;
        if (gone(c, change)) /* as localscripts_find */
            continue;
        for (u32 k = 0; k < c->scripted_count; k++) {
            const GclScripted *s = &c->scripted[k];
            if (s->number == ref.number && s->file == ref.file) {
                target_of(cells[i], s, change, out);
                return true;
            }
        }
        for (u32 r = 0; r < c->ref_count; r++) {
            if (c->ref_ids[r].number != ref.number || c->ref_ids[r].file != ref.file)
                continue;
            target_of_ref(cells[i], r, ref, out);
            return true;
        }
    }
    return false;
}

bool localscripts_find_own(WorldRef ref, ScriptTarget *out, const LoadedScript **script)
{
    *script = NULL;
    if (!localscripts_find_ref(ref, out))
        return false;
    CellSlot *cells[CELLSLOTS_ACTIVE];
    int n = cellview_active_cells(cells, CELLSLOTS_ACTIVE);
    for (int i = 0; i < n; i++) {
        const Cell *c = &cells[i]->cell;
        for (u32 k = 0; k < c->scripted_count; k++) {
            const GclScripted *s = &c->scripted[k];
            if (s->number != ref.number || s->file != ref.file)
                continue;
            const char *id = cell_string(c, s->script);
            const LoadedScript *own = scriptstore_get(id);
            const ScriptInstance *instance =
                own ? scriptlocals_get(s->number, s->file, id, own->locals) : NULL;
            if (instance) {
                scriptlocals_view(instance, &out->locals);
                *script = own;
            }
            return true;
        }
    }
    return true;
}

bool localscripts_start_global(const char *name, const ScriptTarget *target, char *error,
                               size_t error_size)
{
    const LoadedScript *script = scriptstore_get(name);
    /* One that can't load while a run keeps what's loaded (the scripts
     * arena is full) starts all the same: its variables come when it
     * first runs (run_global), as its counts are known then. */
    if (!script && !(scriptstore_locked() && scriptstore_exists(name))) {
        snprintf(error, error_size, "no compiled script %s in the pack", name);
        return false;
    }
    if (!s_ready || !globalscripts_add(name, script ? script->locals : NULL, target)) {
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
    unsigned copied, read;
    scriptstore_counts(&copied, &read);
    read -= s_read_at_start;
    console_printf("scripts loaded: %u read with their cells, %u from the pack mid-frame", copied,
                   read);
    log_info("script",
             "%u objects' scripts, %.2f ms (at most %.2f); %d global scripts running; %u "
             "scripts read with their cells, %u mid-frame",
             (unsigned)s_last_objects, s_last_us / 1000.0, s_peak_us / 1000.0, running, copied,
             read);
    s_peak_us = 0;
    /* What to do next: the functions Guar doesn't have that stopped scripts. */
    ScriptMissing missing[10];
    int n = scriptnames_missing(missing, 10);
    if (n == 0)
        return;
    char line[512]; /* the console wraps it */
    int used =
        snprintf(line, sizeof line,
                 "missing functions, by the scripts they stopped or that went on past them:");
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

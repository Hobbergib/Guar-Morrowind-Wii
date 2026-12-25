#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "core/console.h"
#include "core/log.h"
#include "game/talking.h"
#include "input/input.h"
#include "scene/cellview.h"
#include "script/scriptrun.h"
#include "script/consolescript.h"
#include "script/farrefs.h"
#include "script/localscripts.h"
#include "script/scriptfmt.h"
#include "script/scriptnames.h"
#include "script/scriptops.h"
#include "script/scriptstore.h"
#include "ui/msgbox.h"
#include "world/globals.h"
#include "world/gmst.h"

typedef struct Locals {
    int16_t shorts[SCRIPTRUN_LOCALS];
    int32_t longs[SCRIPTRUN_LOCALS];
    float floats[SCRIPTRUN_LOCALS];
} Locals;

static Locals s_console_locals; /* the console's runs */

/* The run going on: its script's name, and whether it's the console's
 * line (whose reports are its output, every time). */
static const char *s_running = "";
static bool s_line;

/* Reports already made (a hash of script and message, .bss): a script that
 * reports every frame (an object not in the active cells, a script record
 * not found) says it once, not every frame to the console and the SD
 * card's log. Full, it starts again: each says it once more. */
#define REPORTED_MAX 256
static uint32_t s_reported[REPORTED_MAX];
static int s_reported_count;

static bool reported_before(const char *message)
{
    uint32_t hash = scriptlocals_hash(s_running) * 31u ^ scriptlocals_hash(message);
    for (int i = 0; i < s_reported_count; i++)
        if (s_reported[i] == hash)
            return true;
    if (s_reported_count == REPORTED_MAX)
        s_reported_count = 0;
    s_reported[s_reported_count++] = hash;
    return false;
}

static bool in_range(const ScriptLocalsView *l, int type, int index)
{
    return index >= 0 && index < l->count[type];
}

static int get_local_short(void *user, int i)
{
    ScriptLocalsView *l = &((ScriptTarget *)user)->locals;
    return in_range(l, 0, i) ? l->shorts[i] : 0;
}

static int get_local_long(void *user, int i)
{
    ScriptLocalsView *l = &((ScriptTarget *)user)->locals;
    return in_range(l, 1, i) ? l->longs[i] : 0;
}

static float get_local_float(void *user, int i)
{
    ScriptLocalsView *l = &((ScriptTarget *)user)->locals;
    return in_range(l, 2, i) ? l->floats[i] : 0.0f;
}

static void set_local_short(void *user, int i, int v)
{
    ScriptLocalsView *l = &((ScriptTarget *)user)->locals;
    if (in_range(l, 0, i))
        l->shorts[i] = (int16_t)v; /* OpenMW's Locals keep shorts as 16 bits */
}

static void set_local_long(void *user, int i, int v)
{
    ScriptLocalsView *l = &((ScriptTarget *)user)->locals;
    if (in_range(l, 1, i))
        l->longs[i] = v;
}

static void set_local_float(void *user, int i, float v)
{
    ScriptLocalsView *l = &((ScriptTarget *)user)->locals;
    if (in_range(l, 2, i))
        l->floats[i] = v;
}

/* InterpreterContext::messageBox: with buttons, a box to answer
 * (ui/msgbox.h); without, a message that goes after a while, or in a talk
 * one of the things said there (WindowManager::messageBox). */
static void message_box(void *user, const char *message, const char *const *buttons, int count)
{
    (void)user;
    log_info("script", "MessageBox: %s", message);
    for (int i = 0; i < count; i++)
        log_info("script", "  button %d: %s", i, buttons[i]);
    console_printf("MessageBox: %s", message);
    if (count > 0)
        msgbox_show(message, buttons, count);
    else if (!talking_message(message))
        cellview_show_message(message,
                              (float)strlen(message) * gmst_float("fMessageTimePerChar", 0.1f));
}

static void report(void *user, const char *message)
{
    (void)user;
    if (s_line) { /* the line's output: to the log too, as consolescript.h says */
        console_print(message);
        log_quiet("console", "%s", message);
        return;
    }
    if (!reported_before(message))
        log_warn("script", "%s: %s", s_running, message); /* the console shows it too */
}

static int get_global_int(void *user, const char *name)
{
    (void)user;
    return globals_get_int(name);
}

static float get_global_float(void *user, const char *name)
{
    (void)user;
    return globals_get_float(name);
}

static void set_global_int(void *user, const char *name, int value)
{
    (void)user;
    globals_set_int(name, value);
}

static void set_global_float(void *user, const char *name, float value)
{
    (void)user;
    globals_set_float(name, value);
}

static int global_count(void *user)
{
    (void)user;
    return globals_count();
}

static const char *global_name(void *user, int index)
{
    (void)user;
    return globals_name(index);
}

static char global_type(void *user, const char *name)
{
    (void)user;
    return globals_type(name);
}

/* OpenMW names the key bound to an action; here the button, on the
 * controller in use. */
static void action_binding(void *user, const char *action, char *out, size_t size)
{
    (void)user;
    static const struct {
        const char *name;
        InputAction action;
    } k_actions[] = {
        { "#{sActivate}", ACTION_ACTIVATE },
        { "#{sJump}", ACTION_JUMP },
        { "#{sReady_Weapon}", ACTION_ATTACK },
        { "#{sInventory}", ACTION_MENU },
    };
    out[0] = '\0';
    for (size_t i = 0; i < sizeof k_actions / sizeof k_actions[0]; i++)
        if (strcmp(action, k_actions[i].name) == 0)
            snprintf(out, size, "%s", input_button_name(input_last_device(), k_actions[i].action));
}

/* The words about who runs it and the player. */
#define WORD(name, word)                                       \
    static const char *name(void *user)                        \
    {                                                          \
        return talking_word((const ScriptTarget *)user, word); \
    }
WORD(actor_name, WORD_NAME)
WORD(npc_race, WORD_RACE)
WORD(npc_class, WORD_CLASS)
WORD(npc_faction, WORD_FACTION)
WORD(npc_rank, WORD_RANK)
WORD(pc_name, WORD_PC_NAME)
WORD(pc_race, WORD_PC_RACE)
WORD(pc_class, WORD_PC_CLASS)
WORD(pc_rank, WORD_PC_RANK)
WORD(pc_next_rank, WORD_PC_NEXT_RANK)

static const char *cell_name(void *user)
{
    (void)user;
    return cellview_label();
}

static int bounty(void *user)
{
    (void)user;
    return 0;
}

/* Other scripts' variables need objects with scripts running: not yet. */
static int no_member_int(void *user, const char *id, const char *name, bool global)
{
    (void)user;
    (void)global;
    log_warn("script", "%s.%s: other scripts' variables come with local scripts", id, name);
    return 0;
}

static float no_member_float(void *user, const char *id, const char *name, bool global)
{
    return (float)no_member_int(user, id, name, global);
}

static void set_no_member_int(void *user, const char *id, const char *name, int v, bool global)
{
    (void)v;
    no_member_int(user, id, name, global);
}

static void set_no_member_float(void *user, const char *id, const char *name, float v, bool global)
{
    (void)v;
    no_member_int(user, id, name, global);
}

static ScriptContext context_for(ScriptTarget *target)
{
    ScriptContext c = {
        .user = target,
        .get_local_short = get_local_short,
        .get_local_long = get_local_long,
        .get_local_float = get_local_float,
        .set_local_short = set_local_short,
        .set_local_long = set_local_long,
        .set_local_float = set_local_float,
        .message_box = message_box,
        .report = report,
        .get_global_short = get_global_int,
        .get_global_long = get_global_int,
        .get_global_float = get_global_float,
        .set_global_short = set_global_int,
        .set_global_long = set_global_int,
        .set_global_float = set_global_float,
        .global_count = global_count,
        .global_name = global_name,
        .get_global_type = global_type,
        .get_action_binding = action_binding,
        .get_actor_name = actor_name,
        .get_npc_race = npc_race,
        .get_npc_class = npc_class,
        .get_npc_faction = npc_faction,
        .get_npc_rank = npc_rank,
        .get_pc_name = pc_name,
        .get_pc_race = pc_race,
        .get_pc_class = pc_class,
        .get_pc_rank = pc_rank,
        .get_pc_next_rank = pc_next_rank,
        .get_pc_bounty = bounty,
        .get_current_cell_name = cell_name,
        .get_member_short = no_member_int,
        .get_member_long = no_member_int,
        .get_member_float = no_member_float,
        .set_member_short = set_no_member_int,
        .set_member_long = set_no_member_int,
        .set_member_float = set_no_member_float,
    };
    return c;
}

bool scriptrun_run(const LoadedScript *script, ScriptTarget *target, char *error, size_t error_size)
{
    return scriptrun_program(&script->program, script->name, target, error, error_size);
}

/* An answer's result goes on past what Guar doesn't have, if that gives
 * nothing back: it's said once, and counted like what stops a script. */
static int pass_over(void *user, int segment, uint32_t opcode)
{
    const int takes = scriptnames_takes(segment, opcode);
    if (takes < 0)
        return -1;
    char message[96];
    scriptnames_count_missing(segment, opcode);
    snprintf(message, sizeof message, "Guar doesn't have %s yet: it goes on past it",
             scriptnames_find(segment, opcode));
    report(user, message);
    return takes;
}

static bool run_program(const ScriptProgram *program, const char *name, ScriptTarget *target,
                        bool passes_over, char *error, size_t error_size)
{
    ScriptContext c = context_for(target);
    c.pass_over = passes_over ? pass_over : NULL;
    char why[128];
    const char *outer = s_running;
    s_running = name;
    scriptstore_lock(true); /* its program stays while it runs */
    bool ok = scriptvm_run(program, &c, why, sizeof why);
    scriptstore_lock(false);
    s_running = outer;
    if (ok)
        return true;
    int segment;
    uint32_t opcode;
    const char *function = NULL;
    if (scriptvm_unknown(&segment, &opcode)) {
        if (!s_line) /* the report is of the game's scripts, not what was typed */
            scriptnames_count_missing(segment, opcode);
        function = scriptnames_find(segment, opcode);
    }
    if (function)
        snprintf(error, error_size, "%s stopped at %s: Guar doesn't have it yet", name, function);
    else
        snprintf(error, error_size, "%s stopped: %s", name, why);
    return false;
}

bool scriptrun_program(const ScriptProgram *program, const char *name, ScriptTarget *target,
                       char *error, size_t error_size)
{
    return run_program(program, name, target, false, error, error_size);
}

bool scriptrun_result(const ScriptProgram *program, const char *name, ScriptTarget *target,
                      char *error, size_t error_size)
{
    return run_program(program, name, target, true, error, error_size);
}

void scriptrun_fill_in(ScriptTarget *who, const char *text, char *out, size_t size)
{
    ScriptContext c = context_for(who);
    scriptfmt_defines(&c, text, true, out, size);
}

bool scriptrun_line(const ScriptProgram *program, ScriptTarget *target, char *error,
                    size_t error_size)
{
    s_line = true;
    bool ok = scriptrun_program(program, "the line", target, error, error_size);
    s_line = false;
    return ok;
}

ScriptTarget *scriptrun_target(ScriptRuntime *rt)
{
    return rt->context->user;
}

void scriptrun_player(ScriptTarget *out)
{
    memset(out, 0, sizeof *out);
    out->has_ref = true;
    out->is_player = true;
    out->actor = true;
    out->interior = cellview_in_interior();
    out->cell = cellview_label();
    out->scale = 1.0f;
    snprintf(out->object, sizeof out->object, "player");
    guVector feet;
    cellview_player_position(&feet);
    out->pos[0] = feet.x;
    out->pos[1] = feet.y;
    out->pos[2] = feet.z;
    cellview_player_rotation(out->rot);
    /* the player's own reference: placed where it is (no cell placed it) */
    memcpy(out->start_pos, out->pos, sizeof out->pos);
    memcpy(out->start_rot, out->rot, sizeof out->rot);
}

bool scriptrun_find(const char *id, ScriptTarget *out)
{
    if (strcasecmp(id, "player") == 0) {
        scriptrun_player(out);
        return true;
    }
    /* World::searchPtr: the active cells, then any cell (pack/farrefs.bin) */
    return localscripts_find(id, out) || farrefs_find(id, out);
}

bool scriptrun_once(const char *name, char *error, size_t error_size)
{
    const LoadedScript *script = scriptstore_get(name);
    if (!script) {
        snprintf(error, error_size, "no compiled script %s in the pack", name);
        return false;
    }
    for (int t = 0; t < 3; t++) {
        if (script->locals[t] > SCRIPTRUN_LOCALS) {
            snprintf(error, error_size,
                     "%s has %d %s variables; the console holds %d (SCRIPTRUN_LOCALS)",
                     script->name, script->locals[t],
                     t == 0   ? "short"
                     : t == 1 ? "long"
                              : "float",
                     SCRIPTRUN_LOCALS);
            return false;
        }
    }
    memset(&s_console_locals, 0, sizeof s_console_locals);
    ScriptTarget target;
    memset(&target, 0, sizeof target);
    target.locals =
        (ScriptLocalsView){ s_console_locals.shorts,
                            s_console_locals.longs,
                            s_console_locals.floats,
                            { script->locals[0], script->locals[1], script->locals[2] } };
    return scriptrun_run(script, &target, error, error_size);
}

static void cmd_script(int argc, char **argv)
{
    if (argc < 2) {
        console_print("script <id>: run a compiled script once");
        return;
    }
    char error[192];
    if (scriptrun_once(argv[1], error, sizeof error)) {
        console_printf("%s ran", argv[1]);
        log_info("script", "%s ran", argv[1]);
    } else {
        console_print(error);
        log_warn("script", "%s", error);
    }
}

void scriptrun_init(void)
{
    scriptstore_init();
    globals_init();
    scriptops_init();
    localscripts_init();
    consolescript_init();
    console_add_command("script", "script <id>       run a compiled script once", cmd_script);
}

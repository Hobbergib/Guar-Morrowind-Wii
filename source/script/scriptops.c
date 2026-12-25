#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <ogc/lwp_watchdog.h>

#include "core/console.h"
#include "core/log.h"
#include "gfx/video.h"
#include "scene/cellview.h"
#include "script/globalscripts.h"
#include "script/localscripts.h"
#include "script/opcodes.h"
#include "script/scriptai.h"
#include "script/scriptmove.h"
#include "script/scriptops.h"
#include "script/scriptrun.h"
#include "ui/msgbox.h"
#include "world/worldsave.h"

static u32 s_random; /* xorshift32's state */

void scriptops_report(ScriptRuntime *rt, const char *message)
{
    rt->context->report(rt->context->user, message); /* and the log: scriptrun.c */
}

/* A string literal's index at the top of the stack, popped. */
const char *scriptops_pop_string(ScriptRuntime *rt)
{
    if (!scriptvm_need(rt, 1))
        return "";
    const char *s = scriptvm_string_literal(rt, scriptvm_at(rt, 0)->i);
    scriptvm_pop(rt);
    return rt->failed ? "" : s;
}

/* How a function finds the object it works on: OpenMW's ImplicitRef and
 * ExplicitRef. required: an error if there's none (OpenMW throws). */

bool scriptops_implicit(ScriptRuntime *rt, ScriptTarget *out, bool required)
{
    ScriptTarget *t = scriptrun_target(rt);
    if (t->has_ref) {
        *out = *t;
        return true;
    }
    memset(out, 0, sizeof *out);
    if (required) /* MissingImplicitRefError: a global script on its own stops */
        scriptvm_fail(rt, "no implicit reference");
    return false;
}

bool scriptops_explicit(ScriptRuntime *rt, ScriptTarget *out, bool required)
{
    const char *id = scriptops_pop_string(rt);
    if (rt->failed)
        return false;
    if (scriptrun_find(id, out))
        return true;
    memset(out, 0, sizeof *out);
    if (required) /* World::getPtr */
        scriptvm_fail(rt, "Failed to find an instance of object \"%s\"", id);
    return false;
}

static bool disabled(const ScriptTarget *t)
{
    if (t->is_player)
        return false;
    const WorldChange *change = worldstate_find(t->ref);
    return change && (change->flags & WS_DISABLED);
}

/* World::enable and World::disable. */
static void set_disabled(ScriptRuntime *rt, const ScriptTarget *t, bool off)
{
    if (t->is_player) {
        if (off)
            scriptvm_fail(rt, "can not disable player object");
        return;
    }
    if (disabled(t) == off)
        return;
    worldsave_check(worldstate_set_flags(t->ref, WS_DISABLED, off),
                    off ? "disable it" : "enable it");
}

static void enable(ScriptRuntime *rt, ScriptGetRef get)
{
    ScriptTarget t;
    if (get(rt, &t, true))
        set_disabled(rt, &t, false);
}

static void op_enable(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    enable(rt, scriptops_implicit);
}

static void op_enable_explicit(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    enable(rt, scriptops_explicit);
}

static void op_disable(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    ScriptTarget t;
    if (scriptops_implicit(rt, &t, true))
        set_disabled(rt, &t, true);
}

/* OpenMW looks the object up without requiring it here: "some mods
 * insist on trying this". */
static void op_disable_explicit(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    const char *id = scriptops_pop_string(rt);
    if (rt->failed)
        return;
    ScriptTarget t;
    if (!scriptrun_find(id, &t)) {
        char message[96];
        snprintf(message, sizeof message, "Failed to find an instance of object \"%s\"", id);
        scriptops_report(rt, message);
        return;
    }
    set_disabled(rt, &t, true);
}

static void get_disabled(ScriptRuntime *rt, ScriptGetRef get)
{
    ScriptTarget t;
    if (get(rt, &t, true))
        scriptvm_push_int(rt, disabled(&t));
}

static void op_get_disabled(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    get_disabled(rt, scriptops_implicit);
}

static void op_get_disabled_explicit(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    get_disabled(rt, scriptops_explicit);
}

/* RefData::onActivate: nothing activates scripted objects yet. */
static void on_activate(ScriptRuntime *rt, ScriptGetRef get)
{
    ScriptTarget t;
    if (get(rt, &t, true))
        scriptvm_push_int(rt, 0);
}

static void op_on_activate(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    on_activate(rt, scriptops_implicit);
}

static void op_on_activate_explicit(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    on_activate(rt, scriptops_explicit);
}

/* WindowManager::isGuiMode: the console and a message box with buttons
 * are the windows that let scripts run (the menu pauses them). */
static void op_menu_mode(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    scriptvm_push_int(rt, console_is_open() || msgbox_is_open());
}

/* OpGetButtonPressed: MessageBoxManager::readPressedButton. */
static void op_get_button_pressed(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    scriptvm_push_int(rt, msgbox_read_pressed());
}

/* Misc::Rng::rollDice: [0, limit), 0 for 0. */
static void op_random(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    if (!scriptvm_need(rt, 1))
        return;
    int32_t limit = scriptvm_at(rt, 0)->i;
    scriptvm_pop(rt);
    if (limit < 0) {
        scriptvm_fail(rt, "random: argument out of range (Don't be so negative!)");
        return;
    }
    s_random ^= s_random << 13;
    s_random ^= s_random >> 17;
    s_random ^= s_random << 5;
    int32_t roll = (int32_t)(((uint64_t)s_random * (uint32_t)limit) >> 32);
    scriptvm_push_float(rt, (float)roll);
}

static void start_script(ScriptRuntime *rt, ScriptGetRef get)
{
    ScriptTarget target;
    bool has_target = get(rt, &target, false);
    const char *name = scriptops_pop_string(rt);
    if (rt->failed)
        return;
    char message[160];
    if (!scriptstore_exists(name)) {
        snprintf(message, sizeof message,
                 "Failed to start global script '%s': script record not found", name);
        scriptops_report(rt, message);
        return;
    }
    if (!localscripts_start_global(name, has_target ? &target : NULL, message, sizeof message))
        scriptops_report(rt, message);
}

static void op_start_script(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    start_script(rt, scriptops_implicit);
}

static void op_start_script_explicit(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    start_script(rt, scriptops_explicit);
}

static void op_script_running(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    const char *name = scriptops_pop_string(rt);
    if (!rt->failed)
        scriptvm_push_int(rt, globalscripts_running(name));
}

static void op_stop_script(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    const char *name = scriptops_pop_string(rt);
    if (rt->failed)
        return;
    if (!scriptstore_exists(name)) {
        char message[160];
        snprintf(message, sizeof message,
                 "Failed to stop global script '%s': script record not found", name);
        scriptops_report(rt, message);
        return;
    }
    globalscripts_remove(name);
}

/* The frame's duration, at most 0.2 s as OpenMW's. */
float scriptops_frame_seconds(void)
{
    return fminf(video_elapsed_seconds(), 0.2f);
}

static void op_get_seconds_passed(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    scriptvm_push_float(rt, scriptops_frame_seconds());
}

float scriptops_pop_float(ScriptRuntime *rt)
{
    if (!scriptvm_need(rt, 1))
        return 0.0f;
    float value = scriptvm_at(rt, 0)->f;
    scriptvm_pop(rt);
    return value;
}

/* OpenMW's COC: the exterior of that name, else the interior (where it
 * starts), else an error. The pack has no exteriors' names yet. */
static void op_coc(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    const char *cell = scriptops_pop_string(rt);
    if (rt->failed)
        return;
    if (!cellview_has_interior(cell) || !cellview_teleport(cell, NULL, 0.0f))
        scriptvm_fail(rt, "Cell %s is not found", cell);
}

/* COE: the middle of the exterior x, y, on the ground. */
static void op_coe(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    if (!scriptvm_need(rt, 2))
        return;
    int32_t x = scriptvm_at(rt, 0)->i;
    scriptvm_pop(rt);
    int32_t y = scriptvm_at(rt, 0)->i;
    scriptvm_pop(rt);
    guVector feet = { ((float)x + 0.5f) * 8192.0f, ((float)y + 0.5f) * 8192.0f, 0.0f };
    if (!cellview_teleport(NULL, &feet, 0.0f))
        scriptops_report(rt, "COE: that exterior isn't in the pack");
}

static void op_toggle_collision(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    /* OpenMW only reports it (no log line) */
    rt->context->report(rt->context->user,
                        cellview_toggle_collision() ? "Collision -> On" : "Collision -> Off");
}

static void op_cell_changed(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    scriptvm_push_int(rt, cellview_cell_changed() ? 1 : 0);
}

/* OpenMW's OpGetInterior: 1 in an interior (Mournhold's squares too). */
static void op_get_interior(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    scriptvm_push_int(rt, cellview_in_world() && cellview_in_interior());
}

/* OpenMW's OpGetPCCell: whether the player's cell's name starts with the
 * text, any case (ciCompareLen over the text's length). */
static void op_get_pc_cell(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    const char *name = scriptops_pop_string(rt);
    if (rt->failed)
        return;
    const char *current = cellview_cell_name();
    size_t n = strlen(name);
    scriptvm_push_int(rt, current && strlen(current) >= n && strncasecmp(current, name, n) == 0);
}

/* No journal yet: every quest is at 0, as at the start of a game. */
static void op_get_journal_index(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    scriptops_pop_string(rt);
    if (!rt->failed)
        scriptvm_push_int(rt, 0);
}

/* OpenMW's OpGetDistance: from the object (the implicit one isn't
 * required: its absence is reported) to the first instance of an ID. */
static void get_distance(ScriptRuntime *rt, ScriptGetRef get, bool implicit)
{
    ScriptTarget from, to;
    bool has_from = get(rt, &from, !implicit);
    const char *name = scriptops_pop_string(rt);
    if (rt->failed)
        return;
    char message[96];
    if (!has_from) {
        scriptops_report(rt, "Missing implicit ref");
        scriptvm_push_float(rt, 0.0f);
        return;
    }
    if (!scriptrun_find(name, &to)) {
        snprintf(message, sizeof message, "Failed to find an instance of object \"%s\"", name);
        scriptops_report(rt, message);
        scriptvm_push_float(rt, 0.0f);
        return;
    }
    /* OpenMW: in different worldspaces (two interiors, or an interior and
     * outside), as far as a float goes; the vanilla game's large value. */
    bool same = from.interior == to.interior &&
                (!from.interior || (from.cell && to.cell && strcasecmp(from.cell, to.cell) == 0));
    if (!same) {
        scriptvm_push_float(rt, FLT_MAX);
        return;
    }
    double d[3];
    for (int i = 0; i < 3; i++)
        d[i] = (double)to.pos[i] - (double)from.pos[i];
    scriptvm_push_float(rt, (float)sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]));
}

static void op_get_distance(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    get_distance(rt, scriptops_implicit, true);
}

static void op_get_distance_explicit(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    get_distance(rt, scriptops_explicit, false);
}

/* What GetPos, GetAngle, GetStartingPos and GetStartingAngle read. */
typedef enum Axes { AXES_POS, AXES_ANGLE, AXES_START_POS, AXES_START_ANGLE } Axes;

/* OpenMW's: the axis is the string's first letter, x, y or z (anything
 * else gives 0); angles in degrees. */
static void get_axis(ScriptRuntime *rt, ScriptGetRef get, Axes axes)
{
    ScriptTarget t;
    if (!get(rt, &t, true))
        return;
    const char *axis = scriptops_pop_string(rt);
    if (rt->failed)
        return;
    const float *v = axes == AXES_POS         ? t.pos
                     : axes == AXES_ANGLE     ? t.rot
                     : axes == AXES_START_POS ? t.start_pos
                                              : t.start_rot;
    int i = axis[0] == 'x' ? 0 : axis[0] == 'y' ? 1 : axis[0] == 'z' ? 2 : -1;
    float value = i < 0 ? 0.0f : v[i];
    if (i >= 0 && (axes == AXES_ANGLE || axes == AXES_START_ANGLE))
        value = (float)(value * (180.0 / M_PI)); /* osg::RadiansToDegrees */
    scriptvm_push_float(rt, value);
}

static void op_get_pos(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    get_axis(rt, scriptops_implicit, AXES_POS);
}

static void op_get_pos_explicit(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    get_axis(rt, scriptops_explicit, AXES_POS);
}

static void op_get_angle(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    get_axis(rt, scriptops_implicit, AXES_ANGLE);
}

static void op_get_angle_explicit(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    get_axis(rt, scriptops_explicit, AXES_ANGLE);
}

static void op_get_starting_pos(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    get_axis(rt, scriptops_implicit, AXES_START_POS);
}

static void op_get_starting_pos_explicit(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    get_axis(rt, scriptops_explicit, AXES_START_POS);
}

static void op_get_starting_angle(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    get_axis(rt, scriptops_implicit, AXES_START_ANGLE);
}

static void op_get_starting_angle_explicit(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    get_axis(rt, scriptops_explicit, AXES_START_ANGLE);
}

void scriptops_init(void)
{
    static const struct {
        uint32_t opcode;
        ScriptOpcode run;
    } k_ops[] = {
        { OP_CELL_CHANGED, op_cell_changed },
        { OP_GET_INTERIOR, op_get_interior },
        { OP_GET_PC_CELL, op_get_pc_cell },
        { OP_COC, op_coc },
        { OP_COE, op_coe },
        { OP_TOGGLE_COLLISION, op_toggle_collision },
        { OP_GET_JOURNAL_INDEX, op_get_journal_index },
        { OP_ON_ACTIVATE, op_on_activate },
        { OP_ON_ACTIVATE_EXPLICIT, op_on_activate_explicit },
        { OP_MENU_MODE, op_menu_mode },
        { OP_GET_BUTTON_PRESSED, op_get_button_pressed },
        { OP_RANDOM, op_random },
        { OP_SCRIPT_RUNNING, op_script_running },
        { OP_START_SCRIPT, op_start_script },
        { OP_START_SCRIPT_EXPLICIT, op_start_script_explicit },
        { OP_STOP_SCRIPT, op_stop_script },
        { OP_GET_SECONDS_PASSED, op_get_seconds_passed },
        { OP_ENABLE, op_enable },
        { OP_DISABLE, op_disable },
        { OP_GET_DISABLED, op_get_disabled },
        { OP_ENABLE_EXPLICIT, op_enable_explicit },
        { OP_DISABLE_EXPLICIT, op_disable_explicit },
        { OP_GET_DISABLED_EXPLICIT, op_get_disabled_explicit },
        { OP_GET_POS, op_get_pos },
        { OP_GET_POS_EXPLICIT, op_get_pos_explicit },
        { OP_GET_ANGLE, op_get_angle },
        { OP_GET_ANGLE_EXPLICIT, op_get_angle_explicit },
        { OP_GET_STARTING_POS, op_get_starting_pos },
        { OP_GET_STARTING_POS_EXPLICIT, op_get_starting_pos_explicit },
        { OP_GET_STARTING_ANGLE, op_get_starting_angle },
        { OP_GET_STARTING_ANGLE_EXPLICIT, op_get_starting_angle_explicit },
        { OP_GET_DISTANCE, op_get_distance },
        { OP_GET_DISTANCE_EXPLICIT, op_get_distance_explicit },
    };
    for (size_t i = 0; i < sizeof k_ops / sizeof k_ops[0]; i++)
        if (!scriptvm_add(5, k_ops[i].opcode, k_ops[i].run))
            log_error("script", "couldn't add opcode 0x%x", (unsigned)k_ops[i].opcode);
    s_random = (u32)gettime() | 1u;
    scriptmove_init();
    scriptai_init();
}

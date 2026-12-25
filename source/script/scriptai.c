#include <string.h>

#include "core/log.h"
#include "scene/actors.h"
#include "scene/cellview.h"
#include "script/opcodes.h"
#include "script/scriptai.h"
#include "script/scriptops.h"

/* An optional argument, popped. */
static int32_t pop_int(ScriptRuntime *rt)
{
    if (!scriptvm_need(rt, 1))
        return 0;
    int32_t v = scriptvm_at(rt, 0)->i;
    scriptvm_pop(rt);
    return v;
}

static void pop_rest(ScriptRuntime *rt, uint32_t count)
{
    while (count-- > 0 && !rt->failed)
        scriptvm_pop(rt);
}

/* Once all its arguments are popped. */
static void tell(ScriptRuntime *rt, const ScriptTarget *t, const AiPackage *p)
{
    if (rt->failed || !t->actor || t->is_player)
        return;
    if (actors_tell(t->ref, p))
        return;
    scriptops_report(rt, "Too many actors have been told what to do: this one isn't");
}

/* Any argument after a package's own makes it repeat, whatever it says. */
static void travel(ScriptRuntime *rt, uint32_t extra, ScriptGetRef get)
{
    ScriptTarget t;
    if (!get(rt, &t, true))
        return;
    AiPackage p = { .kind = AI_TRAVEL, .repeats = extra > 0 };
    p.to.x = scriptops_pop_float(rt);
    p.to.y = scriptops_pop_float(rt);
    p.to.z = scriptops_pop_float(rt);
    pop_rest(rt, extra);
    tell(rt, &t, &p);
}

/* AIFollow and AIEscort: whom, for how many hours, and where to; with
 * in_cell, the interior that's in comes second. */
static void with_someone(ScriptRuntime *rt, uint32_t extra, ScriptGetRef get, AiKind kind,
                         bool in_cell)
{
    ScriptTarget t;
    if (!get(rt, &t, true))
        return;
    AiPackage p = { .kind = (int8_t)kind, .repeats = extra > 0 };
    p.target = scriptops_pop_string(rt);
    p.cell = in_cell ? scriptops_pop_string(rt) : "";
    p.hours = scriptops_pop_float(rt);
    if (kind == AI_ESCORT)
        p.hours = (float)scriptvm_float_to_int(p.hours);
    p.to.x = scriptops_pop_float(rt);
    p.to.y = scriptops_pop_float(rt);
    p.to.z = scriptops_pop_float(rt);
    pop_rest(rt, extra);
    /* OpenMW checks the name for AIEscortCell only. */
    if (in_cell && kind == AI_ESCORT && !rt->failed && !cellview_has_interior(p.cell))
        return;
    tell(rt, &t, &p);
}

/* How far, for how many hours, at what time; then the chance of the idle
 * itself (unused), of idle2 to idle9, and whether it repeats, which it does
 * when any of those chances is given. */
static void wander(ScriptRuntime *rt, uint32_t extra, ScriptGetRef get)
{
    ScriptTarget t;
    if (!get(rt, &t, true))
        return;
    AiPackage p = { .kind = AI_WANDER };
    p.distance = scriptvm_float_to_int(scriptops_pop_float(rt));
    p.hours = (float)scriptvm_float_to_int(scriptops_pop_float(rt));
    scriptops_pop_float(rt); /* the hour it's meant for: nobody looks */
    p.distance = p.distance > 0 ? p.distance : 0;
    p.hours = p.hours > 0.0f ? p.hours : 0.0f;
    if (extra) {
        extra--;
        pop_int(rt);
    }
    for (int i = 0; i < 8 && extra; i++, extra--) {
        int32_t chance = pop_int(rt);
        p.idles[i] = (uint8_t)(chance < 0 ? 0 : chance > 255 ? 255 : chance);
        p.repeats = true;
    }
    if (extra) {
        extra--;
        p.repeats = pop_int(rt) != 0;
    }
    pop_rest(rt, extra);
    tell(rt, &t, &p);
}

static void ask(ScriptRuntime *rt, ScriptGetRef get, bool done)
{
    ScriptTarget t;
    if (!get(rt, &t, true))
        return;
    const bool actor = t.actor && !t.is_player;
    if (done)
        scriptvm_push_int(rt, actor && actors_ai_done(t.ref));
    else
        scriptvm_push_int(rt, actor ? (int32_t)actors_ai_kind(t.ref) : (int32_t)AI_NONE);
}

/* OpenMW changes the actor's record too, for others with the same ID: those
 * the game's scripts say it of are one of a kind. */
static void set_hello(ScriptRuntime *rt, ScriptGetRef get)
{
    ScriptTarget t;
    if (!get(rt, &t, true))
        return;
    const int32_t hello = pop_int(rt);
    if (rt->failed || !t.actor || t.is_player || actors_set_hello(t.ref, hello))
        return;
    scriptops_report(rt, "Too many actors have been told what to do: this one isn't");
}

#define IMPLICIT_AND_EXPLICIT(name, body)                             \
    static void op_##name(ScriptRuntime *rt, uint32_t arg)            \
    {                                                                 \
        (void)arg;                                                    \
        ScriptGetRef get = scriptops_implicit;                        \
        body;                                                         \
    }                                                                 \
    static void op_##name##_explicit(ScriptRuntime *rt, uint32_t arg) \
    {                                                                 \
        (void)arg;                                                    \
        ScriptGetRef get = scriptops_explicit;                        \
        body;                                                         \
    }

IMPLICIT_AND_EXPLICIT(travel, travel(rt, arg, get))
IMPLICIT_AND_EXPLICIT(wander, wander(rt, arg, get))
IMPLICIT_AND_EXPLICIT(follow, with_someone(rt, arg, get, AI_FOLLOW, false))
IMPLICIT_AND_EXPLICIT(follow_cell, with_someone(rt, arg, get, AI_FOLLOW, true))
IMPLICIT_AND_EXPLICIT(escort, with_someone(rt, arg, get, AI_ESCORT, false))
IMPLICIT_AND_EXPLICIT(escort_cell, with_someone(rt, arg, get, AI_ESCORT, true))
IMPLICIT_AND_EXPLICIT(done, ask(rt, get, true))
IMPLICIT_AND_EXPLICIT(kind, ask(rt, get, false))
IMPLICIT_AND_EXPLICIT(hello, set_hello(rt, get))

void scriptai_init(void)
{
    static const struct {
        int segment;
        uint32_t opcode;
        ScriptOpcode run;
    } k_ops[] = {
        { 3, OP3_AI_TRAVEL, op_travel },
        { 3, OP3_AI_TRAVEL_EXPLICIT, op_travel_explicit },
        { 3, OP3_AI_ESCORT, op_escort },
        { 3, OP3_AI_ESCORT_EXPLICIT, op_escort_explicit },
        { 3, OP3_AI_ESCORT_CELL, op_escort_cell },
        { 3, OP3_AI_ESCORT_CELL_EXPLICIT, op_escort_cell_explicit },
        { 3, OP3_AI_WANDER, op_wander },
        { 3, OP3_AI_WANDER_EXPLICIT, op_wander_explicit },
        { 3, OP3_AI_FOLLOW, op_follow },
        { 3, OP3_AI_FOLLOW_EXPLICIT, op_follow_explicit },
        { 3, OP3_AI_FOLLOW_CELL, op_follow_cell },
        { 3, OP3_AI_FOLLOW_CELL_EXPLICIT, op_follow_cell_explicit },
        { 5, OP_GET_AI_PACKAGE_DONE, op_done },
        { 5, OP_GET_AI_PACKAGE_DONE_EXPLICIT, op_done_explicit },
        { 5, OP_GET_CURRENT_AI_PACKAGE, op_kind },
        { 5, OP_GET_CURRENT_AI_PACKAGE_EXPLICIT, op_kind_explicit },
        { 5, OP_SET_HELLO, op_hello },
        { 5, OP_SET_HELLO_EXPLICIT, op_hello_explicit },
    };
    for (size_t i = 0; i < sizeof k_ops / sizeof k_ops[0]; i++)
        if (!scriptvm_add(k_ops[i].segment, k_ops[i].opcode, k_ops[i].run))
            log_error("script", "couldn't add opcode 0x%x", (unsigned)k_ops[i].opcode);
}

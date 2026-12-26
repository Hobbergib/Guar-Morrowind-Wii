#include <stdio.h>
#include <string.h>

#include "core/log.h"
#include "game/journal.h"
#include "game/talking.h"
#include "script/opcodes.h"
#include "script/scriptops.h"
#include "script/scripttalk.h"
#include "world/worldstate.h"

static int32_t pop_int(ScriptRuntime *rt)
{
    if (!scriptvm_need(rt, 1))
        return 0;
    const int32_t v = scriptvm_at(rt, 0)->i;
    scriptvm_pop(rt);
    return v;
}

/* Each choice's text and, if there's one, its value: 1 without. */
static void op_choice(ScriptRuntime *rt, uint32_t left)
{
    while (left > 0 && !rt->failed) {
        const char *text = scriptops_pop_string(rt);
        left--;
        int32_t value = 1;
        if (left > 0) {
            value = pop_int(rt);
            left--;
        }
        if (!rt->failed)
            talking_add_choice(text, value);
    }
}

static void op_goodbye(ScriptRuntime *rt, uint32_t arg)
{
    (void)rt;
    (void)arg;
    talking_say_goodbye();
}

static void op_add_topic(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    const char *topic = scriptops_pop_string(rt);
    if (rt->failed || talking_add_topic(topic))
        return;
    char message[160];
    snprintf(message, sizeof message, "Failed to add topic '%s': topic record not found", topic);
    scriptops_report(rt, message);
}

static void force_greeting(ScriptRuntime *rt, ScriptGetRef get)
{
    ScriptTarget t;
    if (!get(rt, &t, true))
        return;
    const WorldChange *change = t.is_player ? NULL : worldstate_find(t.ref);
    if (change && (change->flags & WS_DISABLED))
        return;
    if (!t.actor)
        scriptops_report(rt, "Warning: \"forcegreeting\" command works only for actors.");
    else
        talking_to(&t);
}

static void clear_info_actor(ScriptRuntime *rt, ScriptGetRef get)
{
    ScriptTarget t;
    if (get(rt, &t, true))
        talking_clear_info(&t);
}

/* The object it's called on fills in the entry's %Name. */
static void journal(ScriptRuntime *rt, ScriptGetRef get)
{
    ScriptTarget t;
    const bool on = get(rt, &t, false);
    const char *quest = scriptops_pop_string(rt);
    const int32_t index = pop_int(rt);
    if (!rt->failed && !talking_journal(quest, index, on ? &t : NULL) && index > 0)
        scriptvm_fail(rt, "there's no quest %s", quest);
}

static void op_set_journal_index(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    const char *id = scriptops_pop_string(rt);
    const int32_t index = pop_int(rt);
    if (rt->failed)
        return;
    const int quest = journal_quest(id);
    if (quest < 0)
        scriptvm_fail(rt, "there's no quest %s", id);
    else
        journal_set_index(quest, index);
}

static void op_get_journal_index(ScriptRuntime *rt, uint32_t arg)
{
    (void)arg;
    const char *id = scriptops_pop_string(rt);
    if (!rt->failed)
        scriptvm_push_int(rt, journal_index(journal_quest(id)));
}

static void get_disposition(ScriptRuntime *rt, ScriptGetRef get)
{
    ScriptTarget t;
    if (get(rt, &t, true))
        scriptvm_push_int(rt, t.actor && !t.is_player ? talkers_disposition(&t) : 0);
}

static void change_disposition(ScriptRuntime *rt, ScriptGetRef get, bool by)
{
    ScriptTarget t;
    if (!get(rt, &t, true))
        return;
    int32_t value = pop_int(rt);
    if (rt->failed || !t.actor || t.is_player)
        return;
    if (by)
        value += talkers_own_feelings(&t);
    if (!talkers_set_feelings(&t, value))
        scriptops_report(rt, "Too many people have changed their minds: this one hasn't");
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

IMPLICIT_AND_EXPLICIT(force_greeting, force_greeting(rt, get))
IMPLICIT_AND_EXPLICIT(clear_info_actor, clear_info_actor(rt, get))
IMPLICIT_AND_EXPLICIT(journal, journal(rt, get))
IMPLICIT_AND_EXPLICIT(get_disposition, get_disposition(rt, get))
IMPLICIT_AND_EXPLICIT(set_disposition, change_disposition(rt, get, false))
IMPLICIT_AND_EXPLICIT(mod_disposition, change_disposition(rt, get, true))

void scripttalk_init(void)
{
    static const struct {
        int segment;
        uint32_t opcode;
        ScriptOpcode run;
    } k_ops[] = {
        { 3, OP3_CHOICE, op_choice },
        { 5, OP_GOODBYE, op_goodbye },
        { 5, OP_ADD_TOPIC, op_add_topic },
        { 5, OP_FORCE_GREETING, op_force_greeting },
        { 5, OP_FORCE_GREETING_EXPLICIT, op_force_greeting_explicit },
        { 5, OP_CLEAR_INFO_ACTOR, op_clear_info_actor },
        { 5, OP_CLEAR_INFO_ACTOR_EXPLICIT, op_clear_info_actor_explicit },
        { 5, OP_JOURNAL, op_journal },
        { 5, OP_JOURNAL_EXPLICIT, op_journal_explicit },
        { 5, OP_SET_JOURNAL_INDEX, op_set_journal_index },
        { 5, OP_GET_JOURNAL_INDEX, op_get_journal_index },
        { 5, OP_GET_DISPOSITION, op_get_disposition },
        { 5, OP_GET_DISPOSITION_EXPLICIT, op_get_disposition_explicit },
        { 5, OP_SET_DISPOSITION, op_set_disposition },
        { 5, OP_SET_DISPOSITION_EXPLICIT, op_set_disposition_explicit },
        { 5, OP_MOD_DISPOSITION, op_mod_disposition },
        { 5, OP_MOD_DISPOSITION_EXPLICIT, op_mod_disposition_explicit },
    };
    for (size_t i = 0; i < sizeof k_ops / sizeof k_ops[0]; i++)
        if (!scriptvm_add(k_ops[i].segment, k_ops[i].opcode, k_ops[i].run))
            log_error("script", "couldn't add opcode 0x%x", (unsigned)k_ops[i].opcode);
}

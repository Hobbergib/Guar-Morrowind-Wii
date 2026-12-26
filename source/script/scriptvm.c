/*
 * scriptvm.c - OpenMW's MWScript interpreter in C. Each opcode below is the
 * OpenMW class named beside it (components/interpreter: the *opcodes.hpp files), with
 * the same stack use and the same errors; installOpcodes() lists them.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "script/scriptfmt.h"
#include "script/scriptvm.h"

typedef struct GameOpcode {
    uint32_t key; /* segment << 26 | opcode */
    ScriptOpcode run;
} GameOpcode;

static GameOpcode s_opcodes[SCRIPTVM_OPCODES];
static int s_opcode_count;

/* ---- the runtime (OpenMW's Interpreter::Runtime) ---------------------- */

void scriptvm_fail(ScriptRuntime *rt, const char *format, ...)
{
    if (rt->failed)
        return; /* the first error is the one that stopped it */
    rt->failed = true;
    va_list args;
    va_start(args, format);
    vsnprintf(rt->error, sizeof rt->error, format, args);
    va_end(args);
}

bool scriptvm_need(ScriptRuntime *rt, int count)
{
    if (rt->failed)
        return false;
    if (rt->depth < count) {
        /* OpenMW: Runtime::operator[] or pop() on too short a stack */
        scriptvm_fail(rt, rt->depth == 0 && count == 1 ? "stack underflow"
                                                       : "stack index out of range");
        return false;
    }
    return true;
}

ScriptData *scriptvm_at(ScriptRuntime *rt, int index)
{
    static ScriptData s_spare;
    if (index < 0 || index >= rt->depth) {
        scriptvm_fail(rt, "stack index out of range");
        s_spare.i = 0;
        return &s_spare;
    }
    return &rt->stack[rt->depth - 1 - index];
}

void scriptvm_push_int(ScriptRuntime *rt, int32_t value)
{
    if (rt->depth >= SCRIPTVM_STACK) {
        scriptvm_fail(rt, "stack overflow (%d values)", SCRIPTVM_STACK);
        return;
    }
    rt->stack[rt->depth++].i = value;
}

void scriptvm_push_float(ScriptRuntime *rt, float value)
{
    if (rt->depth >= SCRIPTVM_STACK) {
        scriptvm_fail(rt, "stack overflow (%d values)", SCRIPTVM_STACK);
        return;
    }
    rt->stack[rt->depth++].f = value;
}

void scriptvm_pop(ScriptRuntime *rt)
{
    if (rt->depth == 0) {
        scriptvm_fail(rt, "stack underflow");
        return;
    }
    rt->depth--;
}

int32_t scriptvm_int_literal(ScriptRuntime *rt, int index)
{
    if (index < 0 || (uint32_t)index >= rt->program->int_count) {
        scriptvm_fail(rt, "Invalid integer index");
        return 0;
    }
    return rt->program->ints[index];
}

float scriptvm_float_literal(ScriptRuntime *rt, int index)
{
    if (index < 0 || (uint32_t)index >= rt->program->float_count) {
        scriptvm_fail(rt, "Invalid float index");
        return 0.0f;
    }
    return rt->program->floats[index];
}

const char *scriptvm_string_literal(ScriptRuntime *rt, int index)
{
    if (index < 0 || (uint32_t)index >= rt->program->string_count) {
        scriptvm_fail(rt, "Invalid string literal index");
        return "";
    }
    return rt->program->strings[index];
}

int32_t scriptvm_float_to_int(float value)
{
    double v = value;
    if (v != v || v < -2147483648.0 || v > 2147483647.0)
        return INT32_MIN;
    return (int32_t)v;
}

/* ---- game opcodes ------------------------------------------------------ */

static uint32_t key_of(int segment, uint32_t opcode)
{
    return (uint32_t)segment << 26 | opcode;
}

static int find_opcode(uint32_t key)
{
    int lo = 0, hi = s_opcode_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (s_opcodes[mid].key == key)
            return mid;
        if (s_opcodes[mid].key < key)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

static bool is_builtin(int segment, uint32_t opcode)
{
    switch (segment) {
    case 0: return opcode <= 2;
    case 3: return opcode == 0;
    case 5:
        return opcode <= 18 || (opcode >= 20 && opcode <= 37) || (opcode >= 39 && opcode <= 44) ||
               (opcode >= 58 && opcode <= 70);
    default: return false;
    }
}

bool scriptvm_add(int segment, uint32_t opcode, ScriptOpcode run)
{
    static const uint32_t k_limit[6] = { 0x40, 0, 0x400, 0x40000, 0, 0x4000000 };
    if (segment < 0 || segment > 5 || opcode >= k_limit[segment] || !run ||
        is_builtin(segment, opcode) || s_opcode_count >= SCRIPTVM_OPCODES)
        return false;
    uint32_t key = key_of(segment, opcode);
    if (find_opcode(key) >= 0)
        return false; /* OpenMW: "Duplicated interpreter instruction code" */
    int at = s_opcode_count++;
    while (at > 0 && s_opcodes[at - 1].key > key) {
        s_opcodes[at] = s_opcodes[at - 1];
        at--;
    }
    s_opcodes[at] = (GameOpcode){ key, run };
    return true;
}

void scriptvm_clear(void)
{
    s_opcode_count = 0;
}

/* ---- the interpreter's own opcodes ------------------------------------- */

static void store_local(ScriptRuntime *rt, char type)
{
    /* OpStoreLocalShort / Long / Float */
    if (!scriptvm_need(rt, 2))
        return;
    ScriptData data = *scriptvm_at(rt, 0);
    int index = scriptvm_at(rt, 1)->i;
    ScriptContext *c = rt->context;
    if (type == 's')
        c->set_local_short(c->user, index, data.i);
    else if (type == 'l')
        c->set_local_long(c->user, index, data.i);
    else
        c->set_local_float(c->user, index, data.f);
    scriptvm_pop(rt);
    scriptvm_pop(rt);
}

static void fetch_local(ScriptRuntime *rt, char type)
{
    /* OpFetchLocalShort / Long / Float */
    if (!scriptvm_need(rt, 1))
        return;
    ScriptData *top = scriptvm_at(rt, 0);
    ScriptContext *c = rt->context;
    if (type == 's')
        top->i = c->get_local_short(c->user, top->i);
    else if (type == 'l')
        top->i = c->get_local_long(c->user, top->i);
    else
        top->f = c->get_local_float(c->user, top->i);
}

static void store_global(ScriptRuntime *rt, char type)
{
    /* OpStoreGlobalShort / Long / Float */
    if (!scriptvm_need(rt, 2))
        return;
    ScriptData data = *scriptvm_at(rt, 0);
    const char *name = scriptvm_string_literal(rt, scriptvm_at(rt, 1)->i);
    if (rt->failed)
        return;
    ScriptContext *c = rt->context;
    if (type == 's')
        c->set_global_short(c->user, name, data.i);
    else if (type == 'l')
        c->set_global_long(c->user, name, data.i);
    else
        c->set_global_float(c->user, name, data.f);
    scriptvm_pop(rt);
    scriptvm_pop(rt);
}

static void fetch_global(ScriptRuntime *rt, char type)
{
    /* OpFetchGlobalShort / Long / Float */
    if (!scriptvm_need(rt, 1))
        return;
    ScriptData *top = scriptvm_at(rt, 0);
    const char *name = scriptvm_string_literal(rt, top->i);
    if (rt->failed)
        return;
    ScriptContext *c = rt->context;
    if (type == 's')
        top->i = c->get_global_short(c->user, name);
    else if (type == 'l')
        top->i = c->get_global_long(c->user, name);
    else
        top->f = c->get_global_float(c->user, name);
}

/* The variable whose object (or script) and name are so deep in the stack. */
static void *member(ScriptRuntime *rt, int id_at, int name_at, char type, bool global)
{
    const char *id = scriptvm_string_literal(rt, scriptvm_at(rt, id_at)->i);
    const char *name = scriptvm_string_literal(rt, scriptvm_at(rt, name_at)->i);
    if (rt->failed)
        return NULL;
    ScriptContext *c = rt->context;
    char why[sizeof rt->error] = "";
    void *at = c->member(c->user, id, name, type, global, why, sizeof why);
    if (!at)
        scriptvm_fail(rt, "%s", why);
    return at;
}

static void store_member(ScriptRuntime *rt, char type, bool global)
{
    /* OpStoreMemberShort / Long / Float <global> */
    if (!scriptvm_need(rt, 3))
        return;
    const ScriptData data = *scriptvm_at(rt, 0);
    void *at = member(rt, 1, 2, type, global);
    if (!at)
        return;
    if (type == 's')
        *(int16_t *)at = (int16_t)data.i;
    else if (type == 'l')
        *(int32_t *)at = data.i;
    else
        *(float *)at = data.f;
    scriptvm_pop(rt);
    scriptvm_pop(rt);
    scriptvm_pop(rt);
}

static void fetch_member(ScriptRuntime *rt, char type, bool global)
{
    /* OpFetchMemberShort / Long / Float <global> */
    if (!scriptvm_need(rt, 2))
        return;
    const void *at = member(rt, 0, 1, type, global);
    if (!at)
        return;
    scriptvm_pop(rt);
    ScriptData *top = scriptvm_at(rt, 0);
    if (type == 's')
        top->i = *(const int16_t *)at;
    else if (type == 'l')
        top->i = *(const int32_t *)at;
    else
        top->f = *(const float *)at;
}

/* OpAddInt, OpSubInt, OpMulInt, OpDivInt; float with is_float. */
static void arithmetic(ScriptRuntime *rt, char op, bool is_float)
{
    if (!scriptvm_need(rt, 2))
        return;
    ScriptData a = *scriptvm_at(rt, 1), b = *scriptvm_at(rt, 0);
    ScriptData result;
    if (is_float) {
        if (op == '/' && b.f == 0.0f) {
            scriptvm_fail(rt, "division by zero");
            return;
        }
        result.f = op == '+'   ? a.f + b.f
                   : op == '-' ? a.f - b.f
                   : op == '*' ? a.f * b.f
                               : a.f / b.f;
    } else {
        if (op == '/' && b.i == 0) {
            scriptvm_fail(rt, "division by zero");
            return;
        }
        /* Wrapping like OpenMW's on its platforms (two's complement). */
        uint32_t ua = (uint32_t)a.i, ub = (uint32_t)b.i;
        if (op == '+')
            result.i = (int32_t)(ua + ub);
        else if (op == '-')
            result.i = (int32_t)(ua - ub);
        else if (op == '*')
            result.i = (int32_t)(ua * ub);
        else if (a.i == INT32_MIN && b.i == -1)
            result.i = INT32_MIN;
        else
            result.i = a.i / b.i;
    }
    scriptvm_pop(rt);
    *scriptvm_at(rt, 0) = result;
}

/* OpCompare: 0 ==, 1 !=, 2 <, 3 <=, 4 >, 5 >= */
static void compare(ScriptRuntime *rt, int how, bool is_float)
{
    if (!scriptvm_need(rt, 2))
        return;
    ScriptData a = *scriptvm_at(rt, 1), b = *scriptvm_at(rt, 0);
    int result;
    if (is_float) {
        float x = a.f, y = b.f;
        result = how == 0   ? x == y
                 : how == 1 ? x != y
                 : how == 2 ? x < y
                 : how == 3 ? x <= y
                 : how == 4 ? x > y
                            : x >= y;
    } else {
        int32_t x = a.i, y = b.i;
        result = how == 0   ? x == y
                 : how == 1 ? x != y
                 : how == 2 ? x < y
                 : how == 3 ? x <= y
                 : how == 4 ? x > y
                            : x >= y;
    }
    scriptvm_pop(rt);
    scriptvm_at(rt, 0)->i = result;
}

/* OpMessageBox (arg buttons) and OpReport (report). */
static void message(ScriptRuntime *rt, uint32_t buttons, bool report)
{
    if (!scriptvm_need(rt, 1))
        return;
    const char *text = scriptvm_string_literal(rt, scriptvm_at(rt, 0)->i);
    scriptvm_pop(rt);
    const char *labels[SCRIPTVM_BUTTONS];
    if (buttons > SCRIPTVM_BUTTONS) {
        scriptvm_fail(rt, "MessageBox with %u buttons (at most %d)", (unsigned)buttons,
                      SCRIPTVM_BUTTONS);
        return;
    }
    for (uint32_t i = 0; i < buttons; i++) {
        if (!scriptvm_need(rt, 1))
            return;
        /* popped last first: reversed, as OpenMW's std::reverse */
        labels[buttons - 1 - i] = scriptvm_string_literal(rt, scriptvm_at(rt, 0)->i);
        scriptvm_pop(rt);
    }
    char formatted[SCRIPTVM_TEXT];
    scriptfmt_message(rt, text, formatted, sizeof formatted);
    if (rt->failed)
        return;
    if (report)
        rt->context->report(rt->context->user, formatted);
    else
        rt->context->message_box(rt->context->user, formatted, labels, (int)buttons);
}

static void execute_builtin5(ScriptRuntime *rt, uint32_t opcode)
{
    ScriptData *top;
    switch (opcode) {
    case 0: store_local(rt, 's'); return;
    case 1: store_local(rt, 'l'); return;
    case 2: store_local(rt, 'f'); return;
    case 3: /* OpIntToFloat */
        if (scriptvm_need(rt, 1)) {
            top = scriptvm_at(rt, 0);
            top->f = (float)top->i;
        }
        return;
    case 4: /* OpFetchIntLiteral */
        if (scriptvm_need(rt, 1)) {
            top = scriptvm_at(rt, 0);
            top->i = scriptvm_int_literal(rt, top->i);
        }
        return;
    case 5: /* OpFetchFloatLiteral */
        if (scriptvm_need(rt, 1)) {
            top = scriptvm_at(rt, 0);
            top->f = scriptvm_float_literal(rt, top->i);
        }
        return;
    case 6: /* OpFloatToInt */
        if (scriptvm_need(rt, 1)) {
            top = scriptvm_at(rt, 0);
            top->i = scriptvm_float_to_int(top->f);
        }
        return;
    case 7: /* OpNegateInt */
        if (scriptvm_need(rt, 1)) {
            top = scriptvm_at(rt, 0);
            top->i = (int32_t)(0u - (uint32_t)top->i);
        }
        return;
    case 8: /* OpNegateFloat */
        if (scriptvm_need(rt, 1)) {
            top = scriptvm_at(rt, 0);
            top->f = -top->f;
        }
        return;
    case 9: arithmetic(rt, '+', false); return;
    case 10: arithmetic(rt, '+', true); return;
    case 11: arithmetic(rt, '-', false); return;
    case 12: arithmetic(rt, '-', true); return;
    case 13: arithmetic(rt, '*', false); return;
    case 14: arithmetic(rt, '*', true); return;
    case 15: arithmetic(rt, '/', false); return;
    case 16: arithmetic(rt, '/', true); return;
    case 17: /* OpIntToFloat1 */
        if (scriptvm_need(rt, 2)) {
            top = scriptvm_at(rt, 1);
            top->f = (float)top->i;
        }
        return;
    case 18: /* OpFloatToInt1 */
        if (scriptvm_need(rt, 2)) {
            top = scriptvm_at(rt, 1);
            top->i = scriptvm_float_to_int(top->f);
        }
        return;
    case 20: rt->pc = -1; return; /* OpReturn */
    case 21: fetch_local(rt, 's'); return;
    case 22: fetch_local(rt, 'l'); return;
    case 23: fetch_local(rt, 'f'); return;
    case 24: /* OpSkipZero */
    case 25: /* OpSkipNonZero */
        if (scriptvm_need(rt, 1)) {
            int32_t data = scriptvm_at(rt, 0)->i;
            scriptvm_pop(rt);
            if ((opcode == 24) == (data == 0))
                rt->pc++;
        }
        return;
    case 26:
    case 27:
    case 28:
    case 29:
    case 30:
    case 31: compare(rt, (int)opcode - 26, false); return;
    case 32:
    case 33:
    case 34:
    case 35:
    case 36:
    case 37: compare(rt, (int)opcode - 32, true); return;
    case 39: store_global(rt, 's'); return;
    case 40: store_global(rt, 'l'); return;
    case 41: store_global(rt, 'f'); return;
    case 42: fetch_global(rt, 's'); return;
    case 43: fetch_global(rt, 'l'); return;
    case 44: fetch_global(rt, 'f'); return;
    case 58: message(rt, 0, true); return; /* OpReport */
    case 59: store_member(rt, 's', false); return;
    case 60: store_member(rt, 'l', false); return;
    case 61: store_member(rt, 'f', false); return;
    case 62: fetch_member(rt, 's', false); return;
    case 63: fetch_member(rt, 'l', false); return;
    case 64: fetch_member(rt, 'f', false); return;
    case 65: store_member(rt, 's', true); return;
    case 66: store_member(rt, 'l', true); return;
    case 67: store_member(rt, 'f', true); return;
    case 68: fetch_member(rt, 's', true); return;
    case 69: fetch_member(rt, 'l', true); return;
    case 70: fetch_member(rt, 'f', true); return;
    default: break;
    }
}

static bool s_unknown; /* the last run stopped at a game opcode nobody added */
static int s_unknown_segment;
static uint32_t s_unknown_opcode;

bool scriptvm_unknown(int *segment, uint32_t *opcode)
{
    *segment = s_unknown_segment;
    *opcode = s_unknown_opcode;
    return s_unknown;
}

/* A game opcode, or OpenMW's "unknown opcode" error. */
static void execute_game(ScriptRuntime *rt, int segment, uint32_t opcode, uint32_t arg)
{
    int at = find_opcode(key_of(segment, opcode));
    if (at < 0) {
        ScriptContext *c = rt->context;
        int values = c->pass_over ? c->pass_over(c->user, segment, opcode) : -1;
        if (values >= 0) {
            for (values += (int)arg; values > 0 && !rt->failed; values--)
                scriptvm_pop(rt);
            return;
        }
        if (!rt->failed) {
            s_unknown = true;
            s_unknown_segment = segment;
            s_unknown_opcode = opcode;
        }
        scriptvm_fail(rt, "unknown opcode %u in segment %d", (unsigned)opcode, segment);
        return;
    }
    s_opcodes[at].run(rt, arg);
}

/* OpenMW's Interpreter::execute. */
static void execute(ScriptRuntime *rt, uint32_t code)
{
    switch (code >> 30) {
    case 0: {
        uint32_t opcode = code >> 24, arg = code & 0xffffff;
        if (opcode == 0) /* OpPushInt */
            scriptvm_push_int(rt, (int32_t)arg);
        else if (opcode == 1 || opcode == 2) { /* OpJumpForward, OpJumpBackward */
            if (arg == 0)
                scriptvm_fail(rt, "infinite loop");
            else
                rt->pc = opcode == 1 ? rt->pc + (int)arg - 1 : rt->pc - (int)arg - 1;
        } else
            execute_game(rt, 0, opcode, arg);
        return;
    }
    case 2: execute_game(rt, 2, (code >> 20) & 0x3ff, code & 0xfffff); return;
    default: break;
    }
    switch (code >> 26) {
    case 0x30: {
        uint32_t opcode = (code >> 8) & 0x3ffff, arg = code & 0xff;
        if (opcode == 0)
            message(rt, arg, false); /* OpMessageBox */
        else
            execute_game(rt, 3, opcode, arg);
        return;
    }
    case 0x32: {
        uint32_t opcode = code & 0x3ffffff;
        if (is_builtin(5, opcode))
            execute_builtin5(rt, opcode);
        else
            execute_game(rt, 5, opcode, 0);
        return;
    }
    default:
        scriptvm_fail(rt, "opcode outside of the allocated segment range: %u", (unsigned)code);
        return;
    }
}

bool scriptvm_run(const ScriptProgram *program, ScriptContext *context, char *error,
                  size_t error_size)
{
    ScriptRuntime rt;
    rt.program = program;
    rt.context = context;
    rt.pc = 0;
    rt.depth = 0;
    rt.failed = false;
    rt.error[0] = '\0';
    s_unknown = false;
    while (!rt.failed && rt.pc >= 0 && (uint32_t)rt.pc < program->code_count) {
        uint32_t instruction = program->code[rt.pc];
        rt.pc++;
        execute(&rt, instruction);
    }
    if (rt.failed && error && error_size)
        snprintf(error, error_size, "%s", rt.error);
    return !rt.failed;
}

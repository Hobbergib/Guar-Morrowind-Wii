/*
 * scriptvm.h - runs compiled MWScript: a port to C of OpenMW's interpreter
 * (third_party/openmw/components/interpreter), for the bytecode OpenMW's
 * compiler makes (tools/scriptc, on the PC).
 *
 * An instruction is 32 bits; its top bits pick a segment, as in OpenMW's
 * Interpreter::execute: segment 0 (opcode 6 bits, argument 24), 2 (10 and
 * 20), 3 (18 and 8) and 5 (26, no argument). The interpreter's own opcodes
 * are OpenMW's installOpcodes(): literals, locals, globals, other scripts'
 * variables, arithmetic, comparisons, jumps, MessageBox and Report. The
 * game's functions (Enable, AddItem, GetDisposition...) are opcodes too,
 * added by the systems that do them with scriptvm_add(). A script that
 * reaches an opcode nobody added stops with an error, as OpenMW's does.
 *
 * Errors stop the script (OpenMW throws, and a local script then stops
 * running for that object): the run returns false with the reason.
 *
 * Plain C with no libogc dependency, tested against OpenMW's own
 * interpreter on a PC (tests/host/test_scriptvm.cpp). Memory: the stack is
 * on the C stack of the run (SCRIPTVM_STACK entries); the opcode table is
 * .bss.
 */
#ifndef GUAR_SCRIPT_SCRIPTVM_H
#define GUAR_SCRIPT_SCRIPTVM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SCRIPTVM_STACK   256  /* values a run can hold; compiled scripts use few */
#define SCRIPTVM_OPCODES 1024 /* game opcodes that can be added */
#define SCRIPTVM_TEXT    2048 /* longest formatted message, bytes (two on the stack) */
#define SCRIPTVM_BUTTONS 255  /* most buttons a MessageBox can have (8 bits) */

/* A compiled script: OpenMW's Interpreter::Program. */
typedef struct ScriptProgram {
    const uint32_t *code;
    uint32_t code_count;
    const int32_t *ints;
    uint32_t int_count;
    const float *floats;
    uint32_t float_count;
    const char *const *strings;
    uint32_t string_count;
} ScriptProgram;

/* What a script reaches outside itself: OpenMW's Interpreter::Context.
 * Text getters return "" when there's nothing (never NULL). */
typedef struct ScriptContext {
    void *user;
    int (*get_local_short)(void *user, int index);
    int (*get_local_long)(void *user, int index);
    float (*get_local_float)(void *user, int index);
    void (*set_local_short)(void *user, int index, int value);
    void (*set_local_long)(void *user, int index, int value);
    void (*set_local_float)(void *user, int index, float value);
    void (*message_box)(void *user, const char *message, const char *const *buttons, int count);
    void (*report)(void *user, const char *message);
    int (*get_global_short)(void *user, const char *name);
    int (*get_global_long)(void *user, const char *name);
    float (*get_global_float)(void *user, const char *name);
    void (*set_global_short)(void *user, const char *name, int value);
    void (*set_global_long)(void *user, const char *name, int value);
    void (*set_global_float)(void *user, const char *name, float value);
    int (*global_count)(void *user);
    const char *(*global_name)(void *user, int index);
    char (*get_global_type)(void *user, const char *name); /* 's', 'l', 'f', ' ' */
    void (*get_action_binding)(void *user, const char *action, char *out, size_t size);
    const char *(*get_actor_name)(void *user);
    const char *(*get_npc_race)(void *user);
    const char *(*get_npc_class)(void *user);
    const char *(*get_npc_faction)(void *user);
    const char *(*get_npc_rank)(void *user);
    const char *(*get_pc_name)(void *user);
    const char *(*get_pc_race)(void *user);
    const char *(*get_pc_class)(void *user);
    const char *(*get_pc_rank)(void *user);
    const char *(*get_pc_next_rank)(void *user);
    int (*get_pc_bounty)(void *user);
    const char *(*get_current_cell_name)(void *user);
    /* Another script's variable: in the script named id, or (global false)
     * in the script of the object id. */
    int (*get_member_short)(void *user, const char *id, const char *name, bool global);
    int (*get_member_long)(void *user, const char *id, const char *name, bool global);
    float (*get_member_float)(void *user, const char *id, const char *name, bool global);
    void (*set_member_short)(void *user, const char *id, const char *name, int value, bool global);
    void (*set_member_long)(void *user, const char *id, const char *name, int value, bool global);
    void (*set_member_float)(void *user, const char *id, const char *name, float value,
                             bool global);
    /* NULL: a run stops at a game opcode nobody added. Else it may go on past
     * an instruction: how many values that one takes (its optional ones are
     * counted by its argument), or -1 to stop all the same. */
    int (*pass_over)(void *user, int segment, uint32_t opcode);
} ScriptContext;

typedef union ScriptData {
    int32_t i;
    float f;
} ScriptData;

/* One run's state: OpenMW's Interpreter::Runtime. */
typedef struct ScriptRuntime {
    const ScriptProgram *program;
    ScriptContext *context;
    int pc;
    int depth;
    ScriptData stack[SCRIPTVM_STACK];
    bool failed;
    char error[128];
} ScriptRuntime;

/* A game opcode's work; arg is the instruction's argument (0 in segment
 * 5). Report problems with scriptvm_fail() and return. */
typedef void (*ScriptOpcode)(ScriptRuntime *rt, uint32_t arg);

/* Adds a game opcode in segment 0, 2, 3 or 5 (OpenMW's installSegment).
 * False if it's taken, out of range or the table is full. */
bool scriptvm_add(int segment, uint32_t opcode, ScriptOpcode run);

/* Runs a program from its start. False if it stopped with an error;
 * error (if not NULL) then says why. */
bool scriptvm_run(const ScriptProgram *program, ScriptContext *context, char *error,
                  size_t error_size);

/* For opcodes. Stack positions count from the top (0 is the top). Each
 * fails the run (and returns a harmless value) if it's out of range. */
void scriptvm_fail(ScriptRuntime *rt, const char *format, ...)
    __attribute__((format(printf, 2, 3)));
bool scriptvm_need(ScriptRuntime *rt, int count); /* the stack holds count, else fails */
ScriptData *scriptvm_at(ScriptRuntime *rt, int index);
void scriptvm_push_int(ScriptRuntime *rt, int32_t value);
void scriptvm_push_float(ScriptRuntime *rt, float value);
void scriptvm_pop(ScriptRuntime *rt);
int32_t scriptvm_int_literal(ScriptRuntime *rt, int index);
float scriptvm_float_literal(ScriptRuntime *rt, int index);
const char *scriptvm_string_literal(ScriptRuntime *rt, int index);

/* A float as an integer, as OpenMW gets it on its PCs (x86): toward zero,
 * and INT32_MIN for NaN or anything outside int32 (C's cast is undefined
 * there, and the Wii's processor saturates instead). */
int32_t scriptvm_float_to_int(float value);

/* Whether the last run stopped at a game opcode nobody added, and which
 * (to name the function: script/scriptnames.h). */
bool scriptvm_unknown(int *segment, uint32_t *opcode);

/* Forget every added game opcode (for tests). */
void scriptvm_clear(void);

#endif

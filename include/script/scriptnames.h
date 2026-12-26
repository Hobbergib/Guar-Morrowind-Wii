/*
 * scriptnames.h - the names of the game's functions (pack/functions.txt,
 * docs/formats.md), to say which one a script stopped at when Guar doesn't
 * have it yet, and how many scripts each missing one has stopped (the
 * "scripts" console command lists them: which to do next).
 *
 * Memory: the file's text and a table of its lines (12 bytes each), from
 * the heap once at start-up, kept; the counts in .bss (SCRIPTNAMES_MISSING
 * functions; more are left uncounted).
 *
 * Plain C with no libogc dependency, tested on a PC (tests/host/
 * test_scriptnames.c).
 */
#ifndef GUAR_SCRIPT_SCRIPTNAMES_H
#define GUAR_SCRIPT_SCRIPTNAMES_H

#include <stdbool.h>
#include <stdint.h>

#define SCRIPTNAMES_MISSING 128

typedef struct ScriptMissing {
    int segment;
    uint32_t opcode;
    uint32_t count; /* scripts it stopped, or that went on past it */
} ScriptMissing;

/* Takes pack/functions.txt's text (malloc'd; kept, cut up in place). False
 * if text is NULL or holds no function. */
bool scriptnames_load(char *text);

/* A function's name by its opcode, or NULL. */
const char *scriptnames_find(int segment, uint32_t opcode);

/* How many values an instruction takes off the stack besides optional ones
 * (an explicit reference's ID counts), or -1: a function, which gives one, or
 * the list doesn't say (an older pack's). */
int scriptnames_takes(int segment, uint32_t opcode);

/* A script stopped at this function, which Guar doesn't have. */
void scriptnames_count_missing(int segment, uint32_t opcode);

/* The missing functions met, the most counted first: at most max into
 * out; returns how many. */
int scriptnames_missing(ScriptMissing *out, int max);

/* Forgets everything (tests). */
void scriptnames_clear(void);

#endif

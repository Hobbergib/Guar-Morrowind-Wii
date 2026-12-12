/*
 * scriptlocals.h - the local variables of every object whose script has
 * run, kept for the whole game as OpenMW keeps them with the object
 * (RefData's Locals): leaving a cell and coming back finds them as they
 * were. Saved games will carry them (Phase 10).
 *
 * An object is named by its identity (world/worldstate.h). The first run
 * gives it zeroed variables, as many of each type as its script declares;
 * shorts are 16 bits, longs 32, floats floats, as OpenMW's Locals.
 *
 * A hash table with linear probing over a fixed capacity, and the
 * variables bump-allocated behind it: nothing is ever freed. Full is
 * refused (the caller doesn't run that script, and says so), never made
 * room for by dropping another object's variables.
 *
 * Plain C with no libogc dependency, tested on a PC (tests/host/
 * test_scriptlocals.c). The caller gives it its memory (script/
 * localscripts.c: MEM2 on the Wii).
 */
#ifndef GUAR_SCRIPT_SCRIPTLOCALS_H
#define GUAR_SCRIPT_SCRIPTLOCALS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SCRIPTLOCALS_INACTIVE 0x0001 /* its script stopped with an error (OpenMW's mInactive) */

typedef struct ScriptLocalsView {
    int16_t *shorts;
    int32_t *longs;
    float *floats;
    int count[3]; /* shorts, longs, floats */
} ScriptLocalsView;

typedef struct ScriptInstance {
    uint32_t number; /* the object's identity */
    uint16_t file;
    uint16_t flags;  /* SCRIPTLOCALS_INACTIVE; 0x8000 marks a used entry */
    uint32_t script; /* hash of its script's ID (lowercase): another script starts afresh */
    uint16_t count[3];
    uint16_t reserved;
    uint32_t data; /* where its variables are, in bytes past the table */
} ScriptInstance;  /* 24 bytes */

/* The memory a capacity needs, besides the variables themselves. */
size_t scriptlocals_table_size(uint32_t capacity);

/* Starts empty in memory of size bytes (4-byte aligned): the table for
 * capacity objects, the rest for variables. False if it doesn't fit. */
bool scriptlocals_init(void *memory, size_t size, uint32_t capacity);

/* The object's entry, made (variables zeroed) on its first run or when
 * its script changed; NULL when the table or the variables are full. */
ScriptInstance *scriptlocals_get(uint32_t number, uint16_t file, const char *script,
                                 const int count[3]);

/* Variables for anything else (a global script's), zeroed; NULL if full. */
bool scriptlocals_alloc(const int count[3], ScriptLocalsView *out);

void scriptlocals_view(const ScriptInstance *instance, ScriptLocalsView *out);

uint32_t scriptlocals_count(void);
size_t scriptlocals_bytes_used(void); /* of the variables' space */
size_t scriptlocals_bytes_total(void);

/* The hash scriptlocals_get() names scripts by (FNV-1a, ASCII lowercased). */
uint32_t scriptlocals_hash(const char *name);

#endif

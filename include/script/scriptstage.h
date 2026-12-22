/*
 * scriptstage.h - the compiled scripts a cell's objects run, read by the
 * cell loader along with the cell (world/cellslots.c), so the main loop
 * copies them from memory the first time they run instead of reading the
 * SD card in the middle of a frame (script/scriptstore.h).
 *
 * A new place's scripts read one by one on the main loop took 31-53 ms in
 * a frame (Dolphin, docs/status.md): the pack keeps files in hash order, so each read seeks, and
 * seeking backward follows the pack's chain of clusters from its start.
 * The loader reads them in pack order, while the main loop waits for the
 * next frame.
 *
 * Plain C with no libogc dependency: the reading is the caller's, so the
 * plan (repeats out, then pack order) is tested on a PC.
 *
 * Memory: the entries and the files go in the cell slot's arena with the
 * cell (MEM2), and go with it.
 */
#ifndef GUAR_SCRIPT_SCRIPTSTAGE_H
#define GUAR_SCRIPT_SCRIPTSTAGE_H

#include <stdint.h>

typedef struct StagedScript {
    const char *name;  /* the script's ID, from the cell file */
    uint32_t hash;     /* scriptlocals_hash(name): any case */
    uint32_t size;     /* the compiled file's bytes; 0: the pack has none */
    uint32_t position; /* where it is in the pack, to read in order */
    const void *file;  /* NULL: not read (missing, or no room) */
} StagedScript;

/* Takes out repeats (any case), and puts the rest in the order to read
 * them: by position, those the pack doesn't have (size 0) last. Needs each
 * entry's name, hash, size and position. Returns how many are left. */
uint32_t scriptstage_plan(StagedScript *scripts, uint32_t count);

/* The file read for a script by its ID (any case) and hash, and its size;
 * NULL if it wasn't read. */
const void *scriptstage_find(const StagedScript *scripts, uint32_t count, const char *name,
                             uint32_t hash, uint32_t *size);

#endif

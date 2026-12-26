/*
 * farrefs.h - the placed objects scripts name, wherever they are
 * (pack/farrefs.bin, written by tools/converter/farrefs.py;
 * docs/formats.md), for explicit references outside the active cells, as
 * OpenMW's World::searchPtr finds them in any cell: a start script can
 * disable an object a long way off. What a script does to one goes into
 * the world state (world/worldstate.h), which its cell takes up when it
 * loads.
 *
 * Plain C, tested on a PC (tests/host/test_farrefs.c). Memory: the file,
 * which the caller keeps (script/localscripts.c: MEM2, taken at start-up).
 */
#ifndef GUAR_SCRIPT_FARREFS_H
#define GUAR_SCRIPT_FARREFS_H

#include <stdbool.h>
#include <stddef.h>

#include "script/scripttarget.h"

/* Uses the file (kept by the caller). False, using nothing, if it isn't a
 * farrefs.bin this version reads, or it's damaged. */
bool farrefs_use(const void *file, size_t size);
unsigned farrefs_count(void);

/* The first object with this ID (any case) the load order has, not deleted:
 * where it is now and how it's turned (moved, or as its cell placed it), its
 * cell's name (kept with the file) and whether that's an interior; one that
 * has left its cell is where it went (world/away.h), or, if that isn't
 * known, in an interior without a name. Its variables are left empty. */
bool farrefs_find(const char *id, ScriptTarget *out);

#endif

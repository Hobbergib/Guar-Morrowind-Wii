/*
 * farparts.h - the creatures and people scripts send somewhere by name
 * (pack/farparts.bin, tools/converter/farparts.py; docs/formats.md, "Far
 * parts"): each with their part of their own cell's file, so that one whose
 * cell isn't loaded can be brought to life where they're sent (scene/
 * strays.h). The game has 57.
 *
 * Plain C, tested on a PC (tests/host/test_farparts.c). Memory: the file,
 * some 30 KB, which the caller keeps (world/worldsave.c: MEM2).
 */
#ifndef GUAR_WORLD_FARPARTS_H
#define GUAR_WORLD_FARPARTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "world/away.h"

/* Uses the file (kept by the caller). False, using nothing, if it isn't one
 * this version reads, or it's damaged. */
bool farparts_use(const void *file, size_t size);
unsigned farparts_count(void);

/* Fills in someone's record as they are in their own cell: their part of its
 * file, and where that is, which is where they're put too. False: they
 * aren't in it. */
bool farparts_fill(WorldRef ref, AwayActor *out);

#endif

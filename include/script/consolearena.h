/*
 * consolearena.h - where C++'s allocations go: Guar's only C++ is OpenMW's
 * script compiler, for the console (script/consolecompile.h). While a typed
 * line is compiled and run, every operator new comes from this arena, and
 * all of it is dropped when the line is done, so the standard library's
 * allocations can never fragment the heap (docs/roadmap.md, Phase 7).
 * Outside a line (start-up: the compiler's table of the game's functions,
 * the C++ library's own) they come from the heap, once, and stay.
 *
 * A line that needs more than the arena has gets std::bad_alloc, which the
 * compiler's caller reports ("too long for the console's memory").
 *
 * Memory: the caller's block (script/consolescript.c: MEM2, CONSOLEARENA_SIZE).
 */
#ifndef GUAR_SCRIPT_CONSOLEARENA_H
#define GUAR_SCRIPT_CONSOLEARENA_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CONSOLEARENA_SIZE (64 * 1024) /* a line takes 1-2 KB (Dolphin) */

void consolearena_init(void *memory, size_t size);

/* From now on, C++'s allocations come from the arena (false if it has no
 * memory: they stay on the heap). */
bool consolearena_begin(void);

/* Drops everything allocated since consolearena_begin(); back to the heap.
 * Nothing allocated in between may be used after this. */
void consolearena_end(void);

/* The most the arena held during the last line, and ever. */
size_t consolearena_last_peak(void);
size_t consolearena_peak(void);

#ifdef __cplusplus
}
#endif

#endif

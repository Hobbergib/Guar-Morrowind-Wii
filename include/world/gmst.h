/*
 * gmst.h - the game's settings (GMST records) by name, from the pack
 * (pack/gmst.bin, docs/formats.md, "Game settings"): the numbers in OpenMW's
 * formulas and the interface's words, as mods and translations have them.
 * Names are found whatever their case.
 *
 * What's asked for has a value to give when the pack hasn't the setting
 * (one from before them): Morrowind.esm's.
 *
 * Memory: the file's, some 40 KB, given by the caller (main.c: MEM2). Plain
 * C, tested on a PC (tests/host/test_gmst.c).
 */
#ifndef GUAR_WORLD_GMST_H
#define GUAR_WORLD_GMST_H

#include <stdbool.h>
#include <stddef.h>

/* Uses the file at memory, which stays there. False if it isn't one. */
bool gmst_open(const void *memory, size_t size);

float gmst_float(const char *name, float otherwise);
int gmst_int(const char *name, int otherwise);
const char *gmst_string(const char *name, const char *otherwise);

#endif

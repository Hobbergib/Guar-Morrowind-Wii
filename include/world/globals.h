/*
 * globals.h - the game's global variables (GLOB records), as OpenMW's
 * MWWorld::Globals keeps them: shorts and longs as 32-bit integers, floats
 * as floats (ESM::Variant), starting from the values the converter wrote
 * to pack/globals.txt. Names are found without regard to case.
 *
 * Reading an integer from a float global, or the other way round, converts
 * as OpenMW's Variant does (a C cast).
 *
 * GameHour, DaysPassed, Day, Month, Year and TimeScale are the game's
 * calendar (world/gametime.h), as OpenMW's DateTimeManager keeps it: set
 * by a script, the calendar takes the value as OpenMW does (an hour past
 * 24 moves the day on), and each frame the calendar moves on and writes
 * them back (globals_advance_time). A game without all six has no time.
 *
 * Memory: the table, GLOBALS_MAX entries of 16 bytes, in .bss; the names
 * in the text file read at start-up (heap, kept for the run).
 * Not yet saved: saved games come in Phase 10.
 */
#ifndef GUAR_WORLD_GLOBALS_H
#define GUAR_WORLD_GLOBALS_H

#include <stdbool.h>

#define GLOBALS_MAX 2048

/* Reads pack/globals.txt. Call after gamedata_init(). */
void globals_init(void);

int globals_count(void);
const char *globals_name(int index);

/* 's', 'l', 'f', or ' ' when there's no such global. */
char globals_type(const char *name);

int globals_get_int(const char *name);
float globals_get_float(const char *name);
void globals_set_int(const char *name, int value);
void globals_set_float(const char *name, float value);

/* World::advanceTime: game time moves on by so many real seconds (at
 * TimeScale), and GameHour, DaysPassed, Day, Month and Year show it. */
void globals_advance_time(float seconds);

/* The calendar, or NULL if the game has no time (its globals missing). */
struct GameTime;
const struct GameTime *globals_time(void);

#endif

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/console.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "script/scriptvm.h"
#include "world/gametime.h"
#include "world/globals.h"

#define GLOBALS_NAME "pack/globals.txt"

typedef struct Global {
    uint32_t hash; /* of the lowercase name, to find it */
    char type;
    const char *name;
    union {
        int32_t i;
        float f;
    } value;
} Global;

static Global s_globals[GLOBALS_MAX]; /* sorted by hash */
static int s_count;
static char *s_text; /* the file, its names cut out in place */

/* The calendar (world/gametime.h), when the game has its six globals. */
enum { T_HOUR, T_DAYS_PASSED, T_DAY, T_MONTH, T_YEAR, T_SCALE, T_COUNT };
static const char *const k_time_names[T_COUNT] = { "GameHour", "DaysPassed", "Day",
                                                   "Month",    "Year",       "TimeScale" };
static Global *s_time_globals[T_COUNT];
static bool s_time_ready;
static GameTime s_time;

static uint32_t hash_name(const char *name)
{
    uint32_t h = 2166136261u; /* FNV-1a */
    for (; *name; name++) {
        h ^= (uint8_t)tolower((unsigned char)*name);
        h *= 16777619u;
    }
    return h;
}

static Global *find(const char *name)
{
    uint32_t h = hash_name(name);
    int lo = 0, hi = s_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (s_globals[mid].hash < h)
            lo = mid + 1;
        else if (s_globals[mid].hash > h)
            hi = mid - 1;
        else {
            /* the first with this hash, then the one with this name */
            while (mid > 0 && s_globals[mid - 1].hash == h)
                mid--;
            for (; mid < s_count && s_globals[mid].hash == h; mid++)
                if (strcasecmp(s_globals[mid].name, name) == 0)
                    return &s_globals[mid];
            return NULL;
        }
    }
    return NULL;
}

static int by_hash(const void *a, const void *b)
{
    uint32_t x = ((const Global *)a)->hash, y = ((const Global *)b)->hash;
    return x < y ? -1 : x > y;
}

static void cmd_global(int argc, char **argv)
{
    if (argc < 2) {
        console_printf("%d globals; global <name> [value] shows or sets one", s_count);
        return;
    }
    Global *g = find(argv[1]);
    if (!g) {
        console_printf("no global %s", argv[1]);
        return;
    }
    if (argc >= 3) { /* as a script setting it (the calendar takes it too) */
        if (g->type == 'f')
            globals_set_float(g->name, strtof(argv[2], NULL));
        else
            globals_set_int(g->name, (int)strtol(argv[2], NULL, 10));
    }
    if (g->type == 'f')
        console_printf("%s (float) = %g", g->name, (double)g->value.f);
    else
        console_printf("%s (%s) = %d", g->name, g->type == 's' ? "short" : "long", (int)g->value.i);
}

static int as_int(const Global *g)
{
    return g->type == 'f' ? scriptvm_float_to_int(g->value.f) : g->value.i;
}

static float as_float(const Global *g)
{
    return g->type == 'f' ? g->value.f : (float)g->value.i;
}

/* DateTimeManager::setup: a new game's calendar, from the globals. */
static void time_setup(void)
{
    for (int i = 0; i < T_COUNT; i++) {
        s_time_globals[i] = find(k_time_names[i]);
        if (!s_time_globals[i]) {
            log_info("globals", "no %s global: game time doesn't run", k_time_names[i]);
            return;
        }
    }
    s_time = (GameTime){ as_float(s_time_globals[T_HOUR]), as_int(s_time_globals[T_DAYS_PASSED]),
                         as_int(s_time_globals[T_DAY]),    as_int(s_time_globals[T_MONTH]),
                         as_int(s_time_globals[T_YEAR]),   as_float(s_time_globals[T_SCALE]) };
    s_time_ready = true;
    log_info("globals", "game time: %.2f h, day %d of month %d, %d (time scale %.0f)",
             (double)s_time.hour, s_time.day, s_time.month, s_time.year, (double)s_time.scale);
}

/* DateTimeManager::updateGlobalFloat and updateGlobalInt: a script (or
 * the console) set one of the calendar's globals. */
static void time_set(const Global *g, double value, int as_integer)
{
    if (!s_time_ready)
        return;
    if (g == s_time_globals[T_HOUR])
        gametime_set_hour(&s_time, value);
    else if (g == s_time_globals[T_DAY])
        gametime_set_day(&s_time, as_integer);
    else if (g == s_time_globals[T_MONTH])
        gametime_set_month(&s_time, as_integer);
    else if (g == s_time_globals[T_YEAR])
        s_time.year = as_integer;
    else if (g == s_time_globals[T_SCALE])
        s_time.scale = (float)value;
    else if (g == s_time_globals[T_DAYS_PASSED])
        s_time.days_passed = as_integer;
}

static void store(Global *g, float f, int i)
{
    if (g->type == 'f')
        g->value.f = f;
    else
        g->value.i = i;
}

void globals_advance_time(float seconds)
{
    if (!s_time_ready)
        return;
    /* World::advanceTime: the calendar's globals written as it is now */
    gametime_advance(&s_time, gametime_hours(&s_time, seconds));
    store(s_time_globals[T_HOUR], s_time.hour, scriptvm_float_to_int(s_time.hour));
    store(s_time_globals[T_DAYS_PASSED], (float)s_time.days_passed, s_time.days_passed);
    store(s_time_globals[T_DAY], (float)s_time.day, s_time.day);
    store(s_time_globals[T_MONTH], (float)s_time.month, s_time.month);
    store(s_time_globals[T_YEAR], (float)s_time.year, s_time.year);
}

const GameTime *globals_time(void)
{
    return s_time_ready ? &s_time : NULL;
}

void globals_init(void)
{
    console_add_command("global", "global <name> [v]  show or set a global variable", cmd_global);
    s_text = gamedata_load_text(GLOBALS_NAME, NULL);
    if (!s_text) {
        log_info("globals", "no %s in the data", GLOBALS_NAME);
        return;
    }
    int skipped = 0;
    for (char *line = strtok(s_text, "\n"); line; line = strtok(NULL, "\n")) {
        char *type = strchr(line, '\t');
        char *value = type ? strchr(type + 1, '\t') : NULL;
        if (!value)
            continue;
        if (s_count >= GLOBALS_MAX) {
            skipped++;
            continue;
        }
        *type++ = '\0';
        *value++ = '\0';
        Global *g = &s_globals[s_count++];
        g->name = line;
        g->hash = hash_name(line);
        g->type = *type;
        if (g->type == 'f')
            g->value.f = strtof(value, NULL);
        else
            g->value.i = (int32_t)strtol(value, NULL, 10);
    }
    qsort(s_globals, (size_t)s_count, sizeof s_globals[0], by_hash);
    log_info("globals", "%d global variables", s_count);
    if (skipped)
        log_warn("globals", "%d more left out: the table holds %d (GLOBALS_MAX)", skipped,
                 GLOBALS_MAX);
    time_setup();
}

int globals_count(void)
{
    return s_count;
}

const char *globals_name(int index)
{
    return index >= 0 && index < s_count ? s_globals[index].name : "";
}

char globals_type(const char *name)
{
    const Global *g = find(name);
    return g ? g->type : ' ';
}

int globals_get_int(const char *name)
{
    const Global *g = find(name);
    if (!g)
        return 0;
    return g->type == 'f' ? scriptvm_float_to_int(g->value.f) : g->value.i;
}

float globals_get_float(const char *name)
{
    const Global *g = find(name);
    if (!g)
        return 0.0f;
    return g->type == 'f' ? g->value.f : (float)g->value.i;
}

void globals_set_int(const char *name, int value)
{
    Global *g = find(name);
    if (!g)
        return;
    time_set(g, (float)value, value);
    if (g->type == 'f')
        g->value.f = (float)value;
    else
        g->value.i = value;
}

void globals_set_float(const char *name, float value)
{
    Global *g = find(name);
    if (!g)
        return;
    time_set(g, value, scriptvm_float_to_int(value));
    if (g->type == 'f')
        g->value.f = value;
    else
        g->value.i = scriptvm_float_to_int(value);
}

/*
 * settings.h - one registry for every tunable value.
 *
 * Each module registers the variables it wants tunable, with a key, a range,
 * and a line of help. The console's "get" and "set" commands work from this
 * registry, and later the settings file and the settings menu will too, so
 * nothing needs to be listed twice.
 *
 * Keys are "category.name", for example "swing.start_g". The category is the
 * part before the dot.
 *
 * The registry is a fixed table in static memory (.bss); registering never
 * allocates. Plain C with no libogc dependency, so it can be unit-tested on a
 * PC (see tests/host/).
 */
#ifndef GUAR_CORE_SETTINGS_H
#define GUAR_CORE_SETTINGS_H

#include <stdbool.h>
#include <stddef.h>

#define SETTINGS_MAX 64 /* raise when the table fills up */

typedef enum SettingType {
    SETTING_BOOL,
    SETTING_INT,
    SETTING_FLOAT,
} SettingType;

typedef struct Setting {
    const char *key;
    SettingType type;
    void *value;         /* the variable this setting controls */
    float min, max;      /* allowed range (not used for bool) */
    float default_value; /* the variable's value when it was registered */
    const char *help;    /* one short line */
} Setting;

/* Register a variable. Its current value becomes the default. Returns false
 * if the key is already taken or the table is full. */
bool settings_add_bool(const char *key, bool *value, const char *help);
bool settings_add_int(const char *key, int *value, int min, int max, const char *help);
bool settings_add_float(const char *key, float *value, float min, float max, const char *help);

int settings_count(void);
const Setting *settings_at(int index);
const Setting *settings_find(const char *key);

/* Set from text ("1.5", "on", "false", ...), clamped to the range. Returns
 * false and leaves the value alone if the text isn't a valid value. */
bool settings_parse(const Setting *setting, const char *text);

void settings_reset(const Setting *setting);
bool settings_is_default(const Setting *setting);

/* The current value as text: "1.50", "12", "on". */
void settings_format(const Setting *setting, char *buf, size_t size);

/* Forget every registration (for tests). */
void settings_clear(void);

#endif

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
    /* A choice (an int from 0 to count - 1) names its values: names in the
     * file and the console, labels in the menu. NULL for other settings. */
    const char *const *names;
    const char *const *labels;
} Setting;

/* Register a variable. Its current value becomes the default. Returns false
 * if the key is already taken or the table is full. */
bool settings_add_bool(const char *key, bool *value, const char *help);
bool settings_add_int(const char *key, int *value, int min, int max, const char *help);
bool settings_add_float(const char *key, float *value, float min, float max, const char *help);

/* An int that picks one of count named values (0 to count - 1). The file
 * and the console use names[i] ("fira"); the menu shows labels[i] ("Fira
 * Sans"). Both arrays must live as long as the registry. */
bool settings_add_choice(const char *key, int *value, const char *const *names,
                         const char *const *labels, int count, const char *help);

/* The menu's name for a choice's value i (NULL if s isn't a choice or i is
 * out of range). */
const char *settings_choice_label(const Setting *setting, int i);

int settings_count(void);
const Setting *settings_at(int index);
const Setting *settings_find(const char *key);

/* Set from text ("1.5", "on", "false", a choice's name or number, ...), clamped to the range.
 * Returns false and leaves the value alone if the text isn't a valid value. */
bool settings_parse(const Setting *setting, const char *text);

void settings_reset(const Setting *setting);

/* Moves a setting one step up (direction 1) or down (-1), clamped to its
 * range, for the settings menu: a bool toggles; numbers move by 1, 2 or 5
 * times a power of ten, the largest no more than a twentieth of the range
 * (whole numbers by at least 1). Returns whether the value changed. */
bool settings_step(const Setting *setting, int direction);

/* The step settings_step() uses (1 for a bool). */
float settings_step_size(const Setting *setting);
bool settings_is_default(const Setting *setting);

/* The current value as text: "1.50", "12", "on", a choice's name. */
void settings_format(const Setting *setting, char *buf, size_t size);

/*
 * The settings file, settings.cfg: plain text that can be edited on a PC.
 *
 *   # comment
 *   swing.start_g = 1.60
 *
 * Only settings that differ from their defaults are written, so improved
 * defaults reach players who never changed a setting.
 */

/* Writes the file's text into buf. Returns its length, or 0 if it didn't fit. */
size_t settings_write_text(char *buf, size_t size);

/* Applies a file's text. Problems (unknown keys, bad values) are reported
 * through warn, with 1-based line numbers. Returns how many settings were
 * applied. Modifies text (it splits lines in place). */
typedef void (*SettingsWarning)(int line, const char *message);
int settings_read_text(char *text, SettingsWarning warn);

/* Called after a setting is changed from the console, so the file can be
 * saved. NULL turns it off. */
void settings_set_change_hook(void (*hook)(void));
void settings_changed(void);

/* Forget every registration (for tests). */
void settings_clear(void);

#endif

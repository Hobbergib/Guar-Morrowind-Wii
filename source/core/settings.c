#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "core/settings.h"

static Setting s_settings[SETTINGS_MAX];
static int s_count;
static void (*s_change_hook)(void);

static float current(const Setting *s)
{
    switch (s->type) {
    case SETTING_BOOL: return *(bool *)s->value ? 1.0f : 0.0f;
    case SETTING_INT: return (float)*(int *)s->value;
    case SETTING_FLOAT: return *(float *)s->value;
    }
    return 0.0f;
}

static void store(const Setting *s, float v)
{
    if (s->type != SETTING_BOOL) {
        if (v < s->min)
            v = s->min;
        if (v > s->max)
            v = s->max;
    }
    switch (s->type) {
    case SETTING_BOOL: *(bool *)s->value = v != 0.0f; break;
    case SETTING_INT: *(int *)s->value = (int)(v < 0.0f ? v - 0.5f : v + 0.5f); break;
    case SETTING_FLOAT: *(float *)s->value = v; break;
    }
}

static bool add(const char *key, SettingType type, void *value, float min, float max,
                const char *help)
{
    if (s_count >= SETTINGS_MAX || settings_find(key))
        return false;
    Setting *s = &s_settings[s_count++];
    s->key = key;
    s->type = type;
    s->value = value;
    s->min = min;
    s->max = max;
    s->help = help;
    s->names = NULL;
    s->labels = NULL;
    s->default_value = current(s);
    return true;
}

bool settings_add_bool(const char *key, bool *value, const char *help)
{
    return add(key, SETTING_BOOL, value, 0.0f, 1.0f, help);
}

bool settings_add_int(const char *key, int *value, int min, int max, const char *help)
{
    return add(key, SETTING_INT, value, (float)min, (float)max, help);
}

bool settings_add_float(const char *key, float *value, float min, float max, const char *help)
{
    return add(key, SETTING_FLOAT, value, min, max, help);
}

bool settings_add_choice(const char *key, int *value, const char *const *names,
                         const char *const *labels, int count, const char *help)
{
    if (count < 1 || !add(key, SETTING_INT, value, 0.0f, (float)(count - 1), help))
        return false;
    s_settings[s_count - 1].names = names;
    s_settings[s_count - 1].labels = labels;
    return true;
}

const char *settings_choice_label(const Setting *setting, int i)
{
    if (!setting->names || i < 0 || i > (int)setting->max)
        return NULL;
    return setting->labels ? setting->labels[i] : setting->names[i];
}

int settings_count(void)
{
    return s_count;
}

const Setting *settings_at(int index)
{
    return (index >= 0 && index < s_count) ? &s_settings[index] : NULL;
}

const Setting *settings_find(const char *key)
{
    for (int i = 0; i < s_count; i++) {
        if (strcasecmp(s_settings[i].key, key) == 0)
            return &s_settings[i];
    }
    return NULL;
}

static bool parse_bool(const char *text, bool *out)
{
    static const char *const k_on[] = { "1", "on", "true", "yes" };
    static const char *const k_off[] = { "0", "off", "false", "no" };
    for (size_t i = 0; i < sizeof(k_on) / sizeof(k_on[0]); i++) {
        if (strcasecmp(text, k_on[i]) == 0) {
            *out = true;
            return true;
        }
        if (strcasecmp(text, k_off[i]) == 0) {
            *out = false;
            return true;
        }
    }
    return false;
}

bool settings_parse(const Setting *setting, const char *text)
{
    if (setting->type == SETTING_BOOL) {
        bool b;
        if (!parse_bool(text, &b))
            return false;
        store(setting, b ? 1.0f : 0.0f);
        return true;
    }

    for (int i = 0; setting->names && i <= (int)setting->max; i++) {
        if (strcasecmp(text, setting->names[i]) == 0 ||
            (setting->labels && strcasecmp(text, setting->labels[i]) == 0)) {
            store(setting, (float)i);
            return true;
        }
    }
    char *end;
    float v = strtof(text, &end);
    if (end == text || *end != '\0' || !isfinite(v))
        return false;
    store(setting, v);
    return true;
}

void settings_reset(const Setting *setting)
{
    store(setting, setting->default_value);
}

float settings_step_size(const Setting *setting)
{
    if (setting->type == SETTING_BOOL)
        return 1.0f;
    float most = (setting->max - setting->min) / 20.0f;
    float step = 1.0f;
    if (most >= 1.0f) {
        while (step * 10.0f <= most)
            step *= 10.0f;
    } else {
        while (step > most && step > 1e-6f)
            step /= 10.0f;
    }
    if (step * 5.0f <= most)
        step *= 5.0f;
    else if (step * 2.0f <= most)
        step *= 2.0f;
    if (setting->type == SETTING_INT && step < 1.0f)
        step = 1.0f;
    return step;
}

bool settings_step(const Setting *setting, int direction)
{
    float before = current(setting);
    if (setting->type == SETTING_BOOL) {
        store(setting, before != 0.0f ? 0.0f : 1.0f);
        return true;
    }
    float value = before + (float)direction * settings_step_size(setting);
    if (value < setting->min)
        value = setting->min;
    if (value > setting->max)
        value = setting->max;
    store(setting, value);
    return current(setting) != before;
}

bool settings_is_default(const Setting *setting)
{
    return current(setting) == setting->default_value;
}

void settings_format(const Setting *setting, char *buf, size_t size)
{
    switch (setting->type) {
    case SETTING_BOOL: snprintf(buf, size, "%s", *(bool *)setting->value ? "on" : "off"); break;
    case SETTING_INT:
        if (setting->names)
            snprintf(buf, size, "%s", setting->names[*(int *)setting->value]);
        else
            snprintf(buf, size, "%d", *(int *)setting->value);
        break;
    case SETTING_FLOAT: snprintf(buf, size, "%.2f", *(float *)setting->value); break;
    }
}

size_t settings_write_text(char *buf, size_t size)
{
    size_t len = 0;
    int n = snprintf(buf, size,
                     "# Guar settings: one \"key = value\" per line.\n"
                     "# Only settings you've changed are listed. In the console, \"get\" shows\n"
                     "# every setting with its range, and \"reset all\" clears this file.\n");
    if (n < 0 || (size_t)n >= size)
        return 0;
    len = (size_t)n;

    for (int i = 0; i < s_count; i++) {
        const Setting *s = &s_settings[i];
        if (settings_is_default(s))
            continue;
        char value[32];
        settings_format(s, value, sizeof value);
        n = snprintf(buf + len, size - len, "%s = %s\n", s->key, value);
        if (n < 0 || (size_t)n >= size - len)
            return 0;
        len += (size_t)n;
    }
    return len;
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    char *end = s + strlen(s);
    while (end > s && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r'))
        *--end = '\0';
    return s;
}

int settings_read_text(char *text, SettingsWarning warn)
{
    int applied = 0;
    int line_number = 0;
    char *line = text;
    while (line) {
        char *next = strchr(line, '\n');
        if (next)
            *next++ = '\0';
        line_number++;

        line = trim(line);
        if (*line == '\0' || *line == '#' || *line == ';' || *line == '[') {
            line = next;
            continue;
        }

        char message[96];
        char *equals = strchr(line, '=');
        if (!equals) {
            snprintf(message, sizeof message, "expected \"key = value\": %.60s", line);
            if (warn)
                warn(line_number, message);
            line = next;
            continue;
        }
        *equals = '\0';
        char *key = trim(line);
        char *value = trim(equals + 1);

        const Setting *s = settings_find(key);
        if (!s) {
            snprintf(message, sizeof message, "unknown setting %.60s", key);
            if (warn)
                warn(line_number, message);
        } else if (!settings_parse(s, value)) {
            snprintf(message, sizeof message, "bad value for %.40s: %.30s", key, value);
            if (warn)
                warn(line_number, message);
        } else {
            applied++;
        }
        line = next;
    }
    return applied;
}

void settings_set_change_hook(void (*hook)(void))
{
    s_change_hook = hook;
}

void settings_changed(void)
{
    if (s_change_hook)
        s_change_hook();
}

void settings_clear(void)
{
    s_count = 0;
    s_change_hook = NULL;
}

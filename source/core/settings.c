#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "core/settings.h"

static Setting s_settings[SETTINGS_MAX];
static int s_count;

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

bool settings_is_default(const Setting *setting)
{
    return current(setting) == setting->default_value;
}

void settings_format(const Setting *setting, char *buf, size_t size)
{
    switch (setting->type) {
    case SETTING_BOOL: snprintf(buf, size, "%s", *(bool *)setting->value ? "on" : "off"); break;
    case SETTING_INT: snprintf(buf, size, "%d", *(int *)setting->value); break;
    case SETTING_FLOAT: snprintf(buf, size, "%.2f", *(float *)setting->value); break;
    }
}

void settings_clear(void)
{
    s_count = 0;
}

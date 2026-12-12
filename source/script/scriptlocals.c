#include <string.h>

#include "script/scriptlocals.h"

#define USED 0x8000

static ScriptInstance *s_table;
static uint32_t s_capacity, s_count;
static uint8_t *s_data;
static size_t s_data_size, s_data_used;

uint32_t scriptlocals_hash(const char *name)
{
    uint32_t h = 2166136261u;
    for (; *name; name++) {
        uint8_t c = (uint8_t)*name;
        if (c >= 'A' && c <= 'Z')
            c = (uint8_t)(c - 'A' + 'a');
        h ^= c;
        h *= 16777619u;
    }
    return h;
}

size_t scriptlocals_table_size(uint32_t capacity)
{
    return (size_t)capacity * sizeof(ScriptInstance);
}

bool scriptlocals_init(void *memory, size_t size, uint32_t capacity)
{
    s_table = NULL;
    s_capacity = s_count = 0;
    s_data_size = s_data_used = 0;
    if (!memory || capacity == 0 || scriptlocals_table_size(capacity) > size)
        return false;
    s_table = memory;
    s_capacity = capacity;
    memset(s_table, 0, scriptlocals_table_size(capacity));
    s_data = (uint8_t *)memory + scriptlocals_table_size(capacity);
    s_data_size = size - scriptlocals_table_size(capacity);
    return true;
}

static size_t bytes_for(const int count[3])
{
    size_t shorts = ((size_t)count[0] * 2 + 3) & ~(size_t)3; /* longs stay aligned */
    return shorts + (size_t)count[1] * 4 + (size_t)count[2] * 4;
}

/* Zeroed space for variables, as an offset into the data; false if full. */
static bool take(const int count[3], uint32_t *offset)
{
    for (int t = 0; t < 3; t++)
        if (count[t] < 0 || count[t] > 0xFFFF)
            return false;
    size_t bytes = bytes_for(count);
    if (bytes > s_data_size - s_data_used)
        return false;
    *offset = (uint32_t)s_data_used;
    memset(s_data + s_data_used, 0, bytes);
    s_data_used += bytes;
    return true;
}

static void view_at(uint32_t offset, const int count[3], ScriptLocalsView *out)
{
    uint8_t *at = s_data + offset;
    out->shorts = (int16_t *)at;
    at += ((size_t)count[0] * 2 + 3) & ~(size_t)3;
    out->longs = (int32_t *)at;
    at += (size_t)count[1] * 4;
    out->floats = (float *)at;
    for (int t = 0; t < 3; t++)
        out->count[t] = count[t];
}

ScriptInstance *scriptlocals_get(uint32_t number, uint16_t file, const char *script,
                                 const int count[3])
{
    if (!s_table)
        return NULL;
    uint32_t hash = scriptlocals_hash(script);
    uint32_t at = (number * 2654435761u ^ file) % s_capacity;
    for (uint32_t probe = 0; probe < s_capacity; probe++, at = (at + 1) % s_capacity) {
        ScriptInstance *e = &s_table[at];
        if (!(e->flags & USED)) {
            if (s_count + 1 >= s_capacity)
                return NULL; /* keep a free slot, so a missing key ends its search */
            uint32_t offset;
            if (!take(count, &offset))
                return NULL;
            *e = (ScriptInstance){ number,
                                   file,
                                   USED,
                                   hash,
                                   { (uint16_t)count[0], (uint16_t)count[1], (uint16_t)count[2] },
                                   0,
                                   offset };
            s_count++;
            return e;
        }
        if (e->number == number && e->file == file) {
            bool same = e->script == hash;
            for (int t = 0; t < 3; t++)
                same = same && e->count[t] == count[t];
            if (!same) { /* another script now (OpenMW's Locals::configure): fresh variables */
                uint32_t offset;
                if (!take(count, &offset))
                    return NULL;
                e->script = hash;
                for (int t = 0; t < 3; t++)
                    e->count[t] = (uint16_t)count[t];
                e->data = offset;
                e->flags = USED;
            }
            return e;
        }
    }
    return NULL;
}

bool scriptlocals_alloc(const int count[3], ScriptLocalsView *out)
{
    uint32_t offset;
    if (!s_table || !take(count, &offset))
        return false;
    view_at(offset, count, out);
    return true;
}

void scriptlocals_view(const ScriptInstance *instance, ScriptLocalsView *out)
{
    int count[3] = { instance->count[0], instance->count[1], instance->count[2] };
    view_at(instance->data, count, out);
}

uint32_t scriptlocals_count(void)
{
    return s_count;
}

size_t scriptlocals_bytes_used(void)
{
    return s_data_used;
}

size_t scriptlocals_bytes_total(void)
{
    return s_data_size;
}

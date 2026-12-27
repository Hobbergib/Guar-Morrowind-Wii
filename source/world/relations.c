#include <string.h>

#include "world/relations.h"

#define FILE_MAGIC  "GWSR"
#define FILE_VER    1
#define FILE_HEADER 12
#define FILE_ENTRY  10

#define TALKED      1
#define DISPOSITION 2

typedef struct Relation {
    uint32_t number;
    uint16_t file;
    int16_t disposition; /* with DISPOSITION */
    uint8_t flags;
} Relation;

static Relation *s_relations;
static uint32_t s_capacity, s_count;

size_t relations_memory_size(uint32_t capacity)
{
    return sizeof(Relation) * capacity;
}

bool relations_init(void *memory, size_t size, uint32_t capacity)
{
    if (!memory || !capacity || size < relations_memory_size(capacity))
        return false;
    s_relations = memory;
    s_capacity = capacity;
    s_count = 0;
    return true;
}

void relations_clear(void)
{
    s_count = 0;
}

uint32_t relations_count(void)
{
    return s_count;
}

static Relation *find(WorldRef ref)
{
    for (uint32_t i = 0; i < s_count; i++)
        if (s_relations[i].number == ref.number && s_relations[i].file == ref.file)
            return &s_relations[i];
    return NULL;
}

static Relation *find_or_add(WorldRef ref)
{
    Relation *r = find(ref);
    if (r || s_count >= s_capacity)
        return r;
    r = &s_relations[s_count++];
    *r = (Relation){ .number = ref.number, .file = ref.file };
    return r;
}

int relations_disposition(WorldRef ref, int record)
{
    const Relation *r = find(ref);
    return r && (r->flags & DISPOSITION) ? r->disposition : record;
}

bool relations_set_disposition(WorldRef ref, int disposition)
{
    Relation *r = find_or_add(ref);
    if (!r)
        return false;
    r->flags |= DISPOSITION;
    r->disposition = (int16_t)(disposition < INT16_MIN   ? INT16_MIN
                               : disposition > INT16_MAX ? INT16_MAX
                                                         : disposition);
    return true;
}

bool relations_have_talked(WorldRef ref)
{
    const Relation *r = find(ref);
    return r && (r->flags & TALKED);
}

bool relations_talked(WorldRef ref)
{
    Relation *r = find_or_add(ref);
    if (r)
        r->flags |= TALKED;
    return r != NULL;
}

static uint8_t *put(uint8_t *p, uint32_t v, int bytes)
{
    for (int i = bytes - 1; i >= 0; i--)
        *p++ = (uint8_t)(v >> (8 * i));
    return p;
}

static uint32_t get(const uint8_t **p, int bytes)
{
    uint32_t v = 0;
    for (int i = 0; i < bytes; i++)
        v = v << 8 | *(*p)++;
    return v;
}

size_t relations_write(void *buf, size_t size)
{
    const size_t need = FILE_HEADER + (size_t)s_count * FILE_ENTRY;
    if (!buf)
        return need;
    if (size < need)
        return 0;
    uint8_t *p = buf;
    memcpy(p, FILE_MAGIC, 4);
    p = put(p + 4, FILE_VER, 2);
    p = put(p, 0, 2);
    p = put(p, s_count, 4);
    for (uint32_t i = 0; i < s_count; i++) {
        const Relation *r = &s_relations[i];
        p = put(p, r->number, 4);
        p = put(p, r->file, 2);
        p = put(p, (uint16_t)r->disposition, 2);
        p = put(p, r->flags, 2);
    }
    return need;
}

size_t relations_read(const void *buf, size_t size)
{
    const uint8_t *p = buf;
    if (!s_relations || !p || size < FILE_HEADER || memcmp(p, FILE_MAGIC, 4) != 0)
        return 0;
    p += 4;
    if (get(&p, 2) != FILE_VER)
        return 0;
    p += 2;
    const uint32_t count = get(&p, 4);
    if (count > s_capacity || count > (size - FILE_HEADER) / FILE_ENTRY)
        return 0;
    relations_clear();
    for (uint32_t i = 0; i < count; i++) {
        WorldRef ref = { .number = get(&p, 4) };
        ref.file = (uint16_t)get(&p, 2);
        const int16_t disposition = (int16_t)get(&p, 2);
        const uint32_t flags = get(&p, 2);
        Relation *r = find_or_add(ref); /* someone twice: the last counts */
        r->disposition = disposition;
        r->flags = (uint8_t)(flags & (TALKED | DISPOSITION));
    }
    return (size_t)(p - (const uint8_t *)buf);
}

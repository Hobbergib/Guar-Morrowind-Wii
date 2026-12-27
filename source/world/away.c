#include <string.h>
#include <strings.h>

#include "world/away.h"

#define FILE_MAGIC  "GWSA"
#define FILE_VER    1
#define FILE_HEADER 12
#define FILE_PLACE  134
#define FILE_ACTOR  (8 + 2 * FILE_PLACE) /* and its part of its cell's file */

static AwayActor *s_away;
static uint32_t s_capacity, s_count;

size_t away_memory_size(uint32_t capacity)
{
    return sizeof(AwayActor) * capacity;
}

bool away_init(void *memory, size_t size, uint32_t capacity)
{
    if (!memory || !capacity || size < away_memory_size(capacity))
        return false;
    s_away = memory;
    s_capacity = capacity;
    away_clear();
    return true;
}

void away_clear(void)
{
    for (uint32_t i = 0; i < s_capacity; i++)
        s_away[i].used = false;
    s_count = 0;
}

uint32_t away_count(void)
{
    return s_count;
}

AwayActor *away_next(const AwayActor *after)
{
    if (!s_count)
        return NULL;
    for (uint32_t i = after ? (uint32_t)(after - s_away) + 1 : 0; i < s_capacity; i++)
        if (s_away[i].used)
            return &s_away[i];
    return NULL;
}

AwayActor *away_find(WorldRef ref)
{
    for (AwayActor *a = away_next(NULL); a; a = away_next(a))
        if (a->ref.number == ref.number && a->ref.file == ref.file)
            return a;
    return NULL;
}

AwayActor *away_add(WorldRef ref)
{
    AwayActor *a = away_find(ref);
    for (uint32_t i = 0; !a && i < s_capacity; i++) {
        if (s_away[i].used)
            continue;
        a = &s_away[i];
        memset(a, 0, sizeof *a);
        a->ref = ref;
        a->used = true;
        s_count++;
    }
    return a;
}

void away_remove(AwayActor *a)
{
    s_count -= a->used;
    a->used = false;
}

bool away_same_place(const AwayPlace *a, const AwayPlace *b)
{
    if (a->inside != b->inside)
        return false;
    return a->inside ? strcasecmp(a->name, b->name) == 0 : a->x == b->x && a->y == b->y;
}

/* The file format is big-endian, whatever the machine. */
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

static uint8_t *put_place(uint8_t *p, const AwayPlace *a)
{
    p = put(p, a->inside, 2);
    p = put(p, (uint16_t)a->x, 2);
    p = put(p, (uint16_t)a->y, 2);
    memcpy(p, a->name, sizeof a->name);
    return p + sizeof a->name;
}

static void get_place(const uint8_t **p, AwayPlace *a)
{
    a->inside = get(p, 2) != 0;
    a->x = (int16_t)get(p, 2);
    a->y = (int16_t)get(p, 2);
    memcpy(a->name, *p, sizeof a->name - 1);
    a->name[sizeof a->name - 1] = '\0';
    *p += sizeof a->name;
}

size_t away_write(void *buf, size_t size)
{
    size_t need = FILE_HEADER;
    for (const AwayActor *a = away_next(NULL); a; a = away_next(a))
        need += FILE_ACTOR + a->size;
    if (!buf)
        return need;
    if (size < need)
        return 0;
    uint8_t *p = buf;
    memcpy(p, FILE_MAGIC, 4);
    p = put(p + 4, FILE_VER, 2);
    p = put(p, 0, 2);
    p = put(p, s_count, 4);
    for (const AwayActor *a = away_next(NULL); a; a = away_next(a)) {
        p = put(p, a->ref.number, 4);
        p = put(p, a->ref.file, 2);
        p = put(p, a->size, 2);
        p = put_place(put_place(p, &a->home), &a->at);
        memcpy(p, a->file, a->size);
        p += a->size;
    }
    return need;
}

/* Whether every record is all there, so many of them. */
static bool whole(const uint8_t *p, const uint8_t *end, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        if (end - p < FILE_ACTOR)
            return false;
        const uint8_t *at = p + 6;
        const uint32_t size = get(&at, 2);
        p += FILE_ACTOR;
        if (size > AWAY_FILE || (size_t)(end - p) < size)
            return false;
        p += size;
    }
    return true;
}

size_t away_read(const void *buf, size_t size)
{
    const uint8_t *p = buf;
    if (!s_away || !p || size < FILE_HEADER || memcmp(p, FILE_MAGIC, 4) != 0)
        return 0;
    const uint8_t *end = p + size;
    p += 4;
    if (get(&p, 2) != FILE_VER)
        return 0;
    p += 2;
    const uint32_t count = get(&p, 4);
    if (count > s_capacity || !whole(p, end, count))
        return 0;
    away_clear();
    for (uint32_t i = 0; i < count; i++) {
        WorldRef ref = { .number = get(&p, 4) };
        ref.file = (uint16_t)get(&p, 2);
        AwayActor *a = away_add(ref); /* a repeated actor: the last one counts */
        a->size = get(&p, 2);
        get_place(&p, &a->home);
        get_place(&p, &a->at);
        memcpy(a->file, p, a->size);
        p += a->size;
    }
    return (size_t)(p - (const uint8_t *)buf);
}

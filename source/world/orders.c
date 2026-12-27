#include <stdio.h>
#include <string.h>

#include "world/orders.h"

#define FILE_MAGIC  "GWSO"
#define FILE_VER    1
#define FILE_HEADER 12
#define FILE_ORDER  148
#define HELLO_MOST  255

static WorldOrder *s_orders;
static uint32_t s_capacity, s_count;

size_t orders_memory_size(uint32_t capacity)
{
    return sizeof(WorldOrder) * capacity;
}

bool orders_init(void *memory, size_t size, uint32_t capacity)
{
    if (!memory || !capacity || size < orders_memory_size(capacity))
        return false;
    s_orders = memory;
    s_capacity = capacity;
    s_count = 0;
    return true;
}

void orders_clear(void)
{
    s_count = 0;
}

uint32_t orders_count(void)
{
    return s_count;
}

static WorldOrder *find(WorldRef ref)
{
    for (uint32_t i = 0; i < s_count; i++)
        if (s_orders[i].ref.number == ref.number && s_orders[i].ref.file == ref.file)
            return &s_orders[i];
    return NULL;
}

static WorldOrder *find_or_add(WorldRef ref)
{
    WorldOrder *o = find(ref);
    if (o || s_count >= s_capacity)
        return o;
    o = &s_orders[s_count++];
    *o = (WorldOrder){ .ref = ref, .package.target = "", .package.cell = "" };
    return o;
}

const WorldOrder *orders_find(WorldRef ref)
{
    return find(ref);
}

const WorldOrder *orders_tell(WorldRef ref, const AiPackage *package)
{
    WorldOrder *o = find_or_add(ref);
    if (!o)
        return NULL;
    const AiPackage p = *package; /* its texts may be this order's own */
    char target[sizeof o->target], cell[sizeof o->cell];
    snprintf(target, sizeof target, "%s", p.target ? p.target : "");
    snprintf(cell, sizeof cell, "%s", p.cell ? p.cell : "");
    *o = (WorldOrder){
        .ref = ref, .hello = o->hello, .told = true, .package = p, .hours_left = p.hours
    };
    memcpy(o->target, target, sizeof target);
    memcpy(o->cell, cell, sizeof cell);
    o->package.target = o->target;
    o->package.cell = o->cell;
    return o;
}

bool orders_set_hello(WorldRef ref, int hello)
{
    const bool known = find(ref);
    WorldOrder *o = find_or_add(ref);
    if (!o)
        return false;
    o->waiting |= !known;
    o->hello = (uint16_t)(1 + (hello < 0 ? 0 : hello > HELLO_MOST ? HELLO_MOST : hello));
    return true;
}

bool orders_progress(WorldRef ref, bool over, uint8_t first, uint16_t gone, float hours_left,
                     bool spotted, uint32_t number)
{
    WorldOrder *o = find_or_add(ref);
    if (!o)
        return false;
    o->waiting = false;
    if (o->told && over)
        o->package.kind = AI_NONE;
    if (!o->told) {
        o->first = first;
        o->gone = gone;
    }
    o->hours_left = hours_left;
    o->spotted = spotted;
    o->number = number;
    return true;
}

/* The file format is big-endian, whatever the machine. */
static uint8_t *put(uint8_t *p, uint32_t v, int bytes)
{
    for (int i = bytes - 1; i >= 0; i--)
        *p++ = (uint8_t)(v >> (8 * i));
    return p;
}

static uint8_t *put_float(uint8_t *p, float f)
{
    uint32_t v;
    memcpy(&v, &f, 4);
    return put(p, v, 4);
}

static uint32_t get(const uint8_t **p, int bytes)
{
    uint32_t v = 0;
    for (int i = 0; i < bytes; i++)
        v = v << 8 | *(*p)++;
    return v;
}

static float get_float(const uint8_t **p)
{
    uint32_t v = get(p, 4);
    float f;
    memcpy(&f, &v, 4);
    return f;
}

size_t orders_write(void *buf, size_t size)
{
    size_t need = FILE_HEADER + (size_t)s_count * FILE_ORDER;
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
        const WorldOrder *o = &s_orders[i];
        const AiPackage *k = &o->package;
        uint8_t *start = p;
        memset(p, 0, FILE_ORDER);
        p = put(p, o->ref.number, 4);
        p = put(p, o->ref.file, 2);
        p = put(p,
                (o->told ? 1u : 0) | (o->spotted ? 2u : 0) | (k->repeats ? 4u : 0) |
                    (o->waiting ? 8u : 0),
                1);
        p = put(p, o->first, 1);
        p = put(p, o->gone, 2);
        p = put(p, (uint8_t)k->kind, 1);
        p++;
        memcpy(p, k->idles, sizeof k->idles);
        p = put(p + 8, (uint32_t)k->distance, 4);
        p = put_float(p, k->hours);
        p = put_float(p, o->hours_left);
        p = put_float(p, k->to.x);
        p = put_float(p, k->to.y);
        p = put_float(p, k->to.z);
        memcpy(p, o->target, sizeof o->target);
        memcpy(p + sizeof o->target, o->cell, sizeof o->cell);
        put(p + sizeof o->target + sizeof o->cell, o->hello, 2);
        p = start + FILE_ORDER;
    }
    return need;
}

size_t orders_read(const void *buf, size_t size)
{
    const uint8_t *p = buf;
    if (!s_orders || !p || size < FILE_HEADER || memcmp(p, FILE_MAGIC, 4) != 0)
        return 0;
    p += 4;
    if (get(&p, 2) != FILE_VER)
        return 0;
    p += 2;
    uint32_t count = get(&p, 4);
    if (count > s_capacity || size < FILE_HEADER + (size_t)count * FILE_ORDER)
        return 0;
    orders_clear();
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *start = p;
        WorldRef ref = { .number = get(&p, 4) };
        ref.file = (uint16_t)get(&p, 2);
        WorldOrder *o = find_or_add(ref); /* a repeated actor: the last one counts */
        *o = (WorldOrder){ .ref = ref };
        const uint32_t flags = get(&p, 1);
        o->told = flags & 1;
        o->spotted = flags & 2;
        o->package.repeats = flags & 4;
        o->waiting = flags & 8;
        o->first = (uint8_t)get(&p, 1);
        o->gone = (uint16_t)get(&p, 2);
        o->package.kind = (int8_t)get(&p, 1);
        p++;
        memcpy(o->package.idles, p, sizeof o->package.idles);
        p += 8;
        o->package.distance = (int32_t)get(&p, 4);
        o->package.hours = get_float(&p);
        o->hours_left = get_float(&p);
        o->package.to.x = get_float(&p);
        o->package.to.y = get_float(&p);
        o->package.to.z = get_float(&p);
        memcpy(o->target, p, sizeof o->target - 1);
        memcpy(o->cell, p + sizeof o->target, sizeof o->cell - 1);
        p += sizeof o->target + sizeof o->cell;
        o->hello = (uint16_t)get(&p, 2);
        o->package.target = o->target;
        o->package.cell = o->cell;
        p = start + FILE_ORDER;
    }
    return (size_t)(p - (const uint8_t *)buf);
}

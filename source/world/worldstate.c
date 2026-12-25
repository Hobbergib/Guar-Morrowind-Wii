#include <string.h>

#include "world/worldstate.h"

#define EMPTY       0xFFFFu
#define FILE_MAGIC  "GWST"
#define FILE_VER    2  /* 2: an actor's scale is its own, without its race's or record's */
#define FILE_HEADER 12 /* magic, version, reserved, count */
#define FILE_CHANGE 48

_Static_assert(sizeof(WorldChange) == 48, "a world change is 48 bytes");

static WorldChange *s_changes; /* the first s_count are in use */
static uint16_t *s_index;      /* s_mask + 1 entries: an index into s_changes, or EMPTY */
static uint32_t s_mask;
static uint32_t s_capacity;
static uint32_t s_count;
static uint32_t s_generation = 1;
static WorldRef s_recent[WORLDSTATE_RECENT]; /* what each of the last generations changed */
static uint32_t s_all_changed = 1;           /* the last one that changed them all */

/* The index has a power of two entries, at least twice the capacity, so
 * runs stay short. */
static uint32_t index_entries(uint32_t capacity)
{
    uint32_t n = 1;
    while (n < capacity * 2u)
        n <<= 1;
    return n;
}

size_t worldstate_memory_size(uint32_t capacity)
{
    return (size_t)capacity * sizeof(WorldChange) + (size_t)index_entries(capacity) * 2u;
}

static void changed(WorldRef ref)
{
    if (++s_generation == 0)
        s_generation = 1;
    s_recent[s_generation % WORLDSTATE_RECENT] = ref;
}

static void changed_all(void)
{
    changed((WorldRef){ 0 });
    s_all_changed = s_generation;
}

bool worldstate_init(void *memory, size_t size, uint32_t capacity)
{
    if (!memory || capacity == 0 || capacity >= EMPTY || size < worldstate_memory_size(capacity))
        return false;
    s_changes = memory;
    s_index = (uint16_t *)(s_changes + capacity);
    s_mask = index_entries(capacity) - 1u;
    s_capacity = capacity;
    worldstate_clear();
    return true;
}

void worldstate_clear(void)
{
    s_count = 0;
    if (s_index)
        memset(s_index, 0xFF, (size_t)(s_mask + 1u) * 2u);
    changed_all();
}

static uint32_t home(uint32_t number, uint16_t file)
{
    uint32_t h = number * 0x9E3779B1u ^ (uint32_t)file * 0x85EBCA77u;
    return (h ^ (h >> 15)) & s_mask;
}

static bool same(const WorldChange *c, WorldRef ref)
{
    return c->number == ref.number && c->file == ref.file;
}

/* The index entry holding the object, or the empty one where it would go. */
static uint32_t slot_of(WorldRef ref)
{
    uint32_t i = home(ref.number, ref.file);
    while (s_index[i] != EMPTY && !same(&s_changes[s_index[i]], ref))
        i = (i + 1u) & s_mask;
    return i;
}

const WorldChange *worldstate_find(WorldRef ref)
{
    if (!s_index)
        return NULL;
    uint16_t at = s_index[slot_of(ref)];
    return at == EMPTY ? NULL : &s_changes[at];
}

/* The object's change, made empty if it had none; NULL when the pool is full. */
static WorldChange *find_or_add(WorldRef ref)
{
    if (!s_index)
        return NULL;
    uint32_t i = slot_of(ref);
    if (s_index[i] != EMPTY)
        return &s_changes[s_index[i]];
    if (s_count >= s_capacity)
        return NULL;
    WorldChange *c = &s_changes[s_count];
    memset(c, 0, sizeof *c);
    c->number = ref.number;
    c->file = ref.file;
    s_index[i] = (uint16_t)s_count++;
    return c;
}

/* Takes the change at index entry i out: the entries after it in its run
 * shift back where their probe allows, and the last change moves into its
 * place in the array. */
static void remove_at(uint32_t i)
{
    uint16_t gone = s_index[i];
    uint32_t j = i;
    for (;;) {
        j = (j + 1u) & s_mask;
        if (s_index[j] == EMPTY)
            break;
        const WorldChange *c = &s_changes[s_index[j]];
        uint32_t k = home(c->number, c->file);
        /* Stays if its home lies cyclically in (i, j]. */
        bool stays = i <= j ? (k > i && k <= j) : (k > i || k <= j);
        if (!stays) {
            s_index[i] = s_index[j];
            i = j;
        }
    }
    s_index[i] = EMPTY;

    uint16_t last = (uint16_t)(s_count - 1u);
    if (gone != last) {
        s_changes[gone] = s_changes[last];
        WorldRef moved = { s_changes[gone].number, s_changes[gone].file };
        s_index[slot_of(moved)] = gone;
    }
    s_count--;
}

static void remove_if_unchanged(WorldRef ref)
{
    uint32_t i = slot_of(ref);
    if (s_index[i] != EMPTY && s_changes[s_index[i]].flags == 0)
        remove_at(i);
}

WorldResult worldstate_set_flags(WorldRef ref, uint16_t flags, bool on)
{
    const WorldChange *found = worldstate_find(ref);
    uint16_t now = found ? found->flags : 0;
    if ((on ? now | flags : now & ~flags) == now)
        return WS_OK; /* already so */
    WorldChange *c = find_or_add(ref);
    if (!c)
        return WS_FULL;
    if (on)
        c->flags |= flags;
    else
        c->flags &= (uint16_t)~flags;
    remove_if_unchanged(ref);
    changed(ref);
    return WS_OK;
}

WorldResult worldstate_move(WorldRef ref, const WorldPlacement *placement)
{
    WorldChange *c = find_or_add(ref);
    if (!c)
        return WS_FULL;
    if ((c->flags & WS_MOVED) && memcmp(&c->placement, placement, sizeof *placement) == 0)
        return WS_OK; /* already there */
    c->flags |= WS_MOVED;
    c->placement = *placement;
    changed(ref);
    return WS_OK;
}

void worldstate_unmove(WorldRef ref)
{
    if (!s_index)
        return;
    uint32_t i = slot_of(ref);
    if (s_index[i] == EMPTY || !(s_changes[s_index[i]].flags & WS_MOVED))
        return;
    WorldChange *c = &s_changes[s_index[i]];
    c->flags &= (uint16_t) ~(WS_MOVED | WS_HOME);
    memset(&c->placement, 0, sizeof c->placement);
    memset(c->home, 0, sizeof c->home);
    remove_if_unchanged(ref);
    changed(ref);
}

WorldResult worldstate_set_home(WorldRef ref, const float home[3])
{
    WorldChange *c = find_or_add(ref);
    if (!c)
        return WS_FULL;
    if ((c->flags & WS_HOME) && memcmp(c->home, home, sizeof c->home) == 0)
        return WS_OK;
    c->flags |= WS_HOME;
    memcpy(c->home, home, sizeof c->home);
    changed(ref);
    return WS_OK;
}

uint32_t worldstate_count(void)
{
    return s_count;
}

uint32_t worldstate_capacity(void)
{
    return s_capacity;
}

bool worldstate_nearly_full(void)
{
    return s_capacity && (uint64_t)s_count * 10u >= (uint64_t)s_capacity * 9u;
}

uint32_t worldstate_generation(void)
{
    return s_generation;
}

int worldstate_changed_since(uint32_t generation, WorldRef out[WORLDSTATE_RECENT])
{
    uint32_t since = s_generation - generation;
    if (!generation || since > WORLDSTATE_RECENT || s_generation - s_all_changed < since)
        return -1;
    int count = 0;
    for (uint32_t i = 0; i < since; i++) {
        WorldRef ref = s_recent[(s_generation - i) % WORLDSTATE_RECENT];
        bool listed = false;
        for (int k = 0; k < count && !listed; k++)
            listed = out[k].number == ref.number && out[k].file == ref.file;
        if (!listed)
            out[count++] = ref;
    }
    return count;
}

uint32_t worldstate_longest_probe(void)
{
    uint32_t longest = 0;
    for (uint32_t n = 0; n < s_count; n++) {
        const WorldChange *c = &s_changes[n];
        uint32_t i = home(c->number, c->file), steps = 1;
        while (s_index[i] != n) {
            i = (i + 1u) & s_mask;
            steps++;
        }
        if (steps > longest)
            longest = steps;
    }
    return longest;
}

/* The file format is big-endian, whatever the machine. */
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint16_t get16(const uint8_t *p)
{
    return (uint16_t)(p[0] << 8 | p[1]);
}

static void put_float(uint8_t *p, float f)
{
    uint32_t v;
    memcpy(&v, &f, 4);
    put32(p, v);
}

static float get_float(const uint8_t *p)
{
    uint32_t v = get32(p);
    float f;
    memcpy(&f, &v, 4);
    return f;
}

size_t worldstate_write(void *buf, size_t size)
{
    size_t need = FILE_HEADER + (size_t)s_count * FILE_CHANGE;
    if (!buf)
        return need;
    if (size < need)
        return 0;
    uint8_t *p = buf;
    memcpy(p, FILE_MAGIC, 4);
    put16(p + 4, FILE_VER);
    put16(p + 6, 0);
    put32(p + 8, s_count);
    p += FILE_HEADER;
    for (uint32_t n = 0; n < s_count; n++, p += FILE_CHANGE) {
        const WorldChange *c = &s_changes[n];
        memset(p, 0, FILE_CHANGE);
        put32(p, c->number);
        put16(p + 4, c->file);
        put16(p + 6, c->flags);
        for (int k = 0; k < 3; k++) {
            put_float(p + 8 + 4 * k, c->placement.pos[k]);
            put_float(p + 20 + 4 * k, c->placement.rot[k]);
            put_float(p + 36 + 4 * k, c->home[k]);
        }
        put_float(p + 32, c->placement.scale);
    }
    return need;
}

bool worldstate_read(const void *buf, size_t size)
{
    const uint8_t *p = buf;
    if (!s_index || !p || size < FILE_HEADER || memcmp(p, FILE_MAGIC, 4) != 0 ||
        get16(p + 4) != FILE_VER)
        return false;
    uint32_t count = get32(p + 8);
    if (count > s_capacity || size < FILE_HEADER + (size_t)count * FILE_CHANGE)
        return false;

    worldstate_clear();
    p += FILE_HEADER;
    for (uint32_t n = 0; n < count; n++, p += FILE_CHANGE) {
        uint16_t flags = get16(p + 6);
        if (!flags)
            continue;
        WorldRef ref = { get32(p), get16(p + 4) };
        WorldChange *c = find_or_add(ref); /* a repeated object: the last one counts */
        c->flags = flags;
        WorldPlacement *pl = &c->placement;
        for (int k = 0; k < 3; k++) {
            pl->pos[k] = get_float(p + 8 + 4 * k);
            pl->rot[k] = get_float(p + 20 + 4 * k);
            c->home[k] = get_float(p + 36 + 4 * k);
        }
        pl->scale = get_float(p + 32);
    }
    changed_all();
    return true;
}

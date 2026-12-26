#include <stdio.h>
#include <string.h>

#include "world/farparts.h"

#define HEADER   12
#define ENTRY    24
#define INTERIOR 1

static const uint8_t *s_file;
static unsigned s_count;

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)(p[0] << 8 | p[1]);
}

static const uint8_t *entry(unsigned i)
{
    return s_file + HEADER + (size_t)ENTRY * i;
}

/* Its cell's name. */
static const char *home_of(const uint8_t *e)
{
    return (const char *)entry(s_count) + be32(e + 12);
}

/* A number that sorts as the entries are: by file, then number. */
static uint64_t key_of(uint16_t file, uint32_t number)
{
    return (uint64_t)file << 32 | number;
}

bool farparts_use(const void *file, size_t size)
{
    const uint8_t *f = file;
    s_file = NULL;
    s_count = 0;
    if (!f || size < HEADER || memcmp(f, "GFPT", 4) != 0 || be16(f + 4) != 1)
        return false;
    const uint32_t count = be32(f + 8);
    if (count > (size - HEADER) / ENTRY)
        return false;
    const size_t names = HEADER + (size_t)ENTRY * count;
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *e = f + HEADER + (size_t)ENTRY * i;
        const uint32_t name = be32(e + 12), at = be32(e + 16), bytes = be32(e + 20);
        if (name >= size - names || !memchr(f + names + name, '\0', size - names - name) ||
            at > size || bytes > size - at || bytes > AWAY_FILE)
            return false;
    }
    s_file = f;
    s_count = count;
    return true;
}

unsigned farparts_count(void)
{
    return s_count;
}

bool farparts_fill(WorldRef ref, AwayActor *out)
{
    const uint64_t want = key_of(ref.file, ref.number);
    unsigned lo = 0, hi = s_count;
    while (lo < hi) {
        const unsigned mid = (lo + hi) / 2;
        if (key_of(be16(entry(mid) + 4), be32(entry(mid))) < want)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo == s_count || key_of(be16(entry(lo) + 4), be32(entry(lo))) != want)
        return false;
    const uint8_t *e = entry(lo);
    out->home = (AwayPlace){ .inside = be16(e + 6) & INTERIOR,
                             .x = (int16_t)be16(e + 8),
                             .y = (int16_t)be16(e + 10) };
    snprintf(out->home.name, sizeof out->home.name, "%s", home_of(e));
    out->at = out->home;
    out->size = be32(e + 20);
    memcpy(out->file, s_file + be32(e + 16), out->size);
    return true;
}

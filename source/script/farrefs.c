#include <string.h>
#include <strings.h>

#include "script/farrefs.h"
#include "script/scriptlocals.h"
#include "world/away.h"
#include "world/worldstate.h"

#define HEADER        16
#define ENTRY         48
#define FLAG_ACTOR    0x0001
#define FLAG_INTERIOR 0x0002

static const unsigned char *s_file;
static unsigned s_count;
static const char *s_names;
static size_t s_names_size;

/* The file is big-endian (the Wii's order); read it byte by byte so the
 * PC's tests read it the same. */
static uint32_t be32(const unsigned char *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint16_t be16(const unsigned char *p)
{
    return (uint16_t)(p[0] << 8 | p[1]);
}

static float bef(const unsigned char *p)
{
    uint32_t u = be32(p);
    float f;
    memcpy(&f, &u, sizeof f);
    return f;
}

static const char *name_at(uint32_t offset)
{
    if (offset >= s_names_size || !memchr(s_names + offset, '\0', s_names_size - offset))
        return NULL;
    return s_names + offset;
}

bool farrefs_use(const void *file, size_t size)
{
    const unsigned char *f = file;
    s_file = NULL;
    s_count = 0;
    if (!f || size < HEADER || memcmp(f, "GFAR", 4) != 0 || be16(f + 4) != 1)
        return false;
    uint32_t count = be32(f + 8), names = be32(f + 12);
    if (count > (size - HEADER) / ENTRY || names != size - HEADER - (size_t)ENTRY * count)
        return false;
    s_names = (const char *)f + HEADER + (size_t)ENTRY * count;
    s_names_size = names;
    for (uint32_t i = 0; i < count; i++) {
        const unsigned char *e = f + HEADER + (size_t)ENTRY * i;
        if (!name_at(be32(e + 40)) || !name_at(be32(e + 44)))
            return false;
    }
    s_file = f;
    s_count = count;
    return true;
}

unsigned farrefs_count(void)
{
    return s_count;
}

bool farrefs_find(const char *id, ScriptTarget *out)
{
    if (!s_file)
        return false;
    uint32_t hash = scriptlocals_hash(id);
    /* the first entry with the hash: they're sorted by it */
    unsigned lo = 0, hi = s_count;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (be32(s_file + HEADER + (size_t)ENTRY * mid) < hash)
            lo = mid + 1;
        else
            hi = mid;
    }
    for (unsigned i = lo; i < s_count; i++) {
        const unsigned char *e = s_file + HEADER + (size_t)ENTRY * i;
        if (be32(e) != hash)
            break;
        const char *object = name_at(be32(e + 44));
        if (strcasecmp(object, id) != 0)
            continue;
        WorldRef ref = { be32(e + 4), be16(e + 8) };
        const WorldChange *change = worldstate_find(ref);
        const AwayActor *away = change && (change->flags & WS_ELSEWHERE) ? away_find(ref) : NULL;
        if (change && (change->flags & WS_DELETED))
            continue;
        /* Sent to another cell while its own wasn't loaded: which isn't known
         * (no record of it), so it's in none, but scripts go on naming it. */
        const bool lost = change && (change->flags & WS_ELSEWHERE) && !away;
        uint16_t flags = be16(e + 10);
        memset(out, 0, sizeof *out);
        out->has_ref = true;
        out->ref = ref;
        out->actor = flags & FLAG_ACTOR;
        out->interior = lost || (away ? away->at.inside : (flags & FLAG_INTERIOR) != 0);
        out->cell = lost ? NULL : away && away->at.inside ? away->at.name : name_at(be32(e + 40));
        size_t n = strlen(object);
        if (n >= sizeof out->object)
            n = sizeof out->object - 1;
        memcpy(out->object, object, n);
        for (int k = 0; k < 3; k++) {
            out->start_pos[k] = bef(e + 12 + 4 * k);
            out->start_rot[k] = bef(e + 24 + 4 * k);
        }
        out->scale = bef(e + 36);
        bool moved = change && (change->flags & WS_MOVED);
        memcpy(out->pos, moved ? change->placement.pos : out->start_pos, sizeof out->pos);
        memcpy(out->rot, moved ? change->placement.rot : out->start_rot, sizeof out->rot);
        if (moved)
            out->scale = change->placement.scale;
        return true;
    }
    return false;
}

#include <string.h>

#include "core/arena.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "core/mem2.h"
#include "core/pack.h"
#include "script/scriptids.h"

#define SCRIPT_IDS_NAME "pack/scriptids.bin"
#define IDS_HEADER      16
#define IDS_ENTRY       12
#define IDS_NO_SCRIPT   0x7FFFFFFFu
#define IDS_IS_SCRIPT   0x80000000u

static const u8 *s_ids; /* pack/scriptids.bin, as the converter wrote it */
static u32 s_id_count;
static const char *s_id_names;
static u32 s_id_names_size;

static u32 be32(const u8 *p)
{
    return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}

static u64 id_hash_at(u32 i)
{
    const u8 *p = s_ids + IDS_HEADER + IDS_ENTRY * i;
    return (u64)be32(p) << 32 | be32(p + 4);
}

/* The ID's entry, or -1: a binary search by hash (pack_hash, as the
 * converter's id_hash). */
static int find_id(const char *name)
{
    u64 h = pack_hash(name);
    int lo = 0, hi = (int)s_id_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        u64 at = id_hash_at((u32)mid);
        if (at == h)
            return mid;
        if (at < h)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

bool scriptids_has(const char *id)
{
    return find_id(id) >= 0;
}

const char *scriptids_script(const char *id, bool *is_script)
{
    int i = find_id(id);
    if (i < 0)
        return NULL;
    u32 v = be32(s_ids + IDS_HEADER + IDS_ENTRY * (u32)i + 8);
    *is_script = v & IDS_IS_SCRIPT;
    u32 at = v & ~IDS_IS_SCRIPT;
    if (v == IDS_NO_SCRIPT || at >= s_id_names_size)
        return NULL;
    return s_id_names + at;
}

void scriptids_init(void)
{
    u32 size = gamedata_size(SCRIPT_IDS_NAME);
    if (size < IDS_HEADER) {
        log_info("script", "no %s in the pack: scripts can't name each other (build it again)",
                 SCRIPT_IDS_NAME);
        return;
    }
    void *memory = mem2_take(size + 64, "script IDs");
    if (!memory)
        return;
    Arena arena;
    arena_init(&arena, "script IDs", memory, size + 64);
    const u8 *file = gamedata_load(SCRIPT_IDS_NAME, &arena, NULL);
    if (!file || memcmp(file, "GSID", 4) != 0 || be32(file + 4) >> 16 != 1) {
        log_warn("script", "%s isn't a list of IDs this version reads", SCRIPT_IDS_NAME);
        return;
    }
    u32 count = be32(file + 8), names = be32(file + 12);
    if (count > (size - IDS_HEADER) / IDS_ENTRY || names != size - IDS_HEADER - IDS_ENTRY * count) {
        log_warn("script", "%s is damaged", SCRIPT_IDS_NAME);
        return;
    }
    s_ids = file;
    s_id_count = count;
    s_id_names = (const char *)file + IDS_HEADER + IDS_ENTRY * count;
    s_id_names_size = names;
    log_info("script", "%u IDs scripts can name (%u KB)", (unsigned)count, (unsigned)(size / 1024));
}

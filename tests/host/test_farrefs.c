/* Tests for script/farrefs.c: the objects scripts name, found outside the
 * active cells (pack/farrefs.bin, as tools/converter/farrefs.py writes it). */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "script/farrefs.h"
#include "script/scriptlocals.h"
#include "world/away.h"
#include "world/worldstate.h"

static unsigned char s_file[1024];
static size_t s_size;
static unsigned char s_world[64 * 1024];

static void put32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

static void putf(unsigned char *p, float f)
{
    uint32_t u;
    memcpy(&u, &f, sizeof u);
    put32(p, u);
}

typedef struct Entry {
    const char *id, *cell;
    uint32_t number;
    uint16_t file, flags;
    float x;
} Entry;

/* A farrefs.bin of these entries (sorted by hash, then as given). */
static void build(const Entry *entries, int n)
{
    char names[256];
    size_t names_size = 0;
    memset(s_file, 0, sizeof s_file);
    memcpy(s_file, "GFAR", 4);
    s_file[5] = 1;
    put32(s_file + 8, (uint32_t)n);
    int order[8];
    for (int i = 0; i < n; i++)
        order[i] = i;
    for (int i = 0; i < n; i++) /* stable by hash */
        for (int j = i + 1; j < n; j++)
            if (scriptlocals_hash(entries[order[j]].id) < scriptlocals_hash(entries[order[i]].id)) {
                int t = order[i];
                order[i] = order[j];
                order[j] = t;
            }
    for (int k = 0; k < n; k++) {
        const Entry *e = &entries[order[k]];
        unsigned char *p = s_file + 16 + 48 * k;
        put32(p, scriptlocals_hash(e->id));
        put32(p + 4, e->number);
        p[8] = (unsigned char)(e->file >> 8);
        p[9] = (unsigned char)e->file;
        p[11] = (unsigned char)e->flags;
        putf(p + 12, e->x);
        putf(p + 24 + 8, 1.5f); /* turned about z */
        putf(p + 36, 2.0f);
        put32(p + 40, (uint32_t)names_size);
        strcpy(names + names_size, e->cell);
        names_size += strlen(e->cell) + 1;
        put32(p + 44, (uint32_t)names_size);
        strcpy(names + names_size, e->id);
        names_size += strlen(e->id) + 1;
    }
    put32(s_file + 12, (uint32_t)names_size);
    memcpy(s_file + 16 + 48 * n, names, names_size);
    s_size = 16 + 48 * (size_t)n + names_size;
}

int main(void)
{
    assert(worldstate_init(s_world, sizeof s_world, 64));
    ScriptTarget t;
    assert(!farrefs_find("far box", &t)); /* nothing loaded */

    static const Entry k_entries[] = {
        { "Far Box", "Far Room", 1, 0, 2, 10.0f },
        { "far_npc", "Far Room", 3, 0, 3, 1.0f },
        { "far box", "6,6", 5, 1, 0, 49200.0f }, /* the same ID, later in the load order */
    };
    build(k_entries, 3);
    assert(farrefs_use(s_file, s_size));
    assert(farrefs_count() == 3);

    /* any case; the first in the load order; where and how it is */
    assert(farrefs_find("FAR BOX", &t));
    assert(t.has_ref && t.ref.number == 1 && t.ref.file == 0);
    assert(t.interior && !t.actor && strcmp(t.cell, "Far Room") == 0);
    assert(strcmp(t.object, "Far Box") == 0);
    assert(t.pos[0] == 10.0f && t.start_pos[0] == 10.0f && t.rot[2] == 1.5f && t.scale == 2.0f);
    assert(farrefs_find("far_npc", &t) && t.actor && t.interior);
    assert(!farrefs_find("nobody", &t));

    /* moved: where it is now; deleted: the next with the ID */
    WorldPlacement p = { { 7.0f, 8.0f, 9.0f }, { 0.0f, 0.0f, 0.5f }, 3.0f };
    WorldRef first = { 1, 0 };
    assert(worldstate_move(first, &p) == WS_OK);
    assert(farrefs_find("far box", &t) && t.pos[0] == 7.0f && t.scale == 3.0f);
    assert(t.start_pos[0] == 10.0f);
    assert(worldstate_set_flags(first, WS_DELETED, true) == WS_OK);
    assert(farrefs_find("far box", &t) && t.ref.number == 5 && !t.interior);
    assert(strcmp(t.cell, "6,6") == 0);

    /* gone to another cell: found all the same, in none that's known unless
     * there's a record of it (world/away.h) */
    static AwayActor away[2];
    WorldRef npc = { 3, 0 };
    assert(away_init(away, sizeof away, 2) && worldstate_move(npc, &p) == WS_OK);
    assert(worldstate_set_flags(npc, WS_ELSEWHERE, true) == WS_OK && farrefs_find("far_npc", &t));
    assert(t.interior && !t.cell && t.pos[0] == 7.0f && t.start_pos[0] == 1.0f);
    AwayActor *who = away_add(npc);
    who->at = (AwayPlace){ .inside = true, .name = "Near Room" };
    assert(farrefs_find("far_npc", &t) && t.interior && strcmp(t.cell, "Near Room") == 0);
    assert(t.pos[0] == 7.0f && t.start_pos[0] == 1.0f);
    who->at = (AwayPlace){ .x = 1, .y = 2 };
    assert(farrefs_find("far_npc", &t) && !t.interior);
    assert(worldstate_set_flags(npc, WS_DELETED, true) == WS_OK && !farrefs_find("far_npc", &t));
    assert(worldstate_set_flags(npc, WS_DELETED | WS_ELSEWHERE, false) == WS_OK);
    away_clear();

    /* damaged files aren't used */
    s_file[4 + 1] = 2; /* another version */
    assert(!farrefs_use(s_file, s_size) && !farrefs_find("far_npc", &t));
    s_file[4 + 1] = 1;
    assert(!farrefs_use(s_file, s_size - 1));
    put32(s_file + 16 + 40, 9999); /* a name outside the names */
    assert(!farrefs_use(s_file, s_size));

    printf("farrefs: all tests passed\n");
    return 0;
}

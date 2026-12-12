#include <ctype.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "core/gamedata.h"
#include "core/log.h"
#include "script/scriptstore.h"

#define GSC_HEADER 48

static Arena s_arena;
static LoadedScript s_loaded[SCRIPTSTORE_MAX];
static int s_count;

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)(p[0] << 8 | p[1]);
}

void scriptstore_init(void)
{
    arena_init(&s_arena, "scripts", memalign(32, SCRIPTSTORE_ARENA), SCRIPTSTORE_ARENA);
}

Arena *scriptstore_arena(void)
{
    return &s_arena;
}

/* A .gsc in memory as a program. The Wii is big-endian like the file, so
 * its arrays are used where they are; only the strings get a pointer
 * table. False if it isn't a whole .gsc of this version. */
static bool parse(const uint8_t *file, size_t size, LoadedScript *out)
{
    if (size < GSC_HEADER || memcmp(file, "GSCR", 4) != 0 || be16(file + 4) != 1)
        return false;
    uint32_t codes = be32(file + 8), ints = be32(file + 12), floats = be32(file + 16);
    uint32_t strings = be32(file + 20), string_bytes = be32(file + 24);
    uint64_t arrays = 4ull * ((uint64_t)codes + ints + floats + strings);
    if (GSC_HEADER + arrays + string_bytes > size)
        return false;
    const uint8_t *p = file + GSC_HEADER;
    out->program.code = (const uint32_t *)p;
    out->program.code_count = codes;
    out->program.ints = (const int32_t *)(p + 4 * codes);
    out->program.int_count = ints;
    out->program.floats = (const float *)(p + 4 * (codes + ints));
    out->program.float_count = floats;
    const uint8_t *offsets = p + 4 * (codes + ints + floats);
    const char *blob = (const char *)(offsets + 4 * strings);
    const char **table = arena_alloc(&s_arena, sizeof(char *) * (strings ? strings : 1), 4);
    if (!table)
        return false;
    for (uint32_t i = 0; i < strings; i++) {
        uint32_t at = be32(offsets + 4 * i);
        if (at >= string_bytes || blob[string_bytes - 1] != '\0')
            return false;
        table[i] = blob + at;
    }
    out->program.strings = table;
    out->program.string_count = strings;
    for (int t = 0; t < 3; t++)
        out->locals[t] = be16(file + 28 + 2 * t);
    out->local_names = blob + string_bytes;
    /* as many names as the counts, each ending inside the file */
    const char *end = (const char *)file + size;
    const char *at = out->local_names;
    for (int i = 0; i < out->locals[0] + out->locals[1] + out->locals[2]; i++) {
        const char *nul = at < end ? memchr(at, '\0', (size_t)(end - at)) : NULL;
        if (!nul)
            return false;
        at = nul + 1;
    }
    return true;
}

const LoadedScript *scriptstore_get(const char *name)
{
    for (int i = 0; i < s_count; i++)
        if (strcasecmp(s_loaded[i].name, name) == 0)
            return &s_loaded[i];
    char path[64];
    int n = snprintf(path, sizeof path, "scripts/%s.gsc", name);
    if (n < 0 || (size_t)n >= sizeof path || strlen(name) >= sizeof s_loaded[0].name)
        return NULL;
    for (char *c = path; *c; c++)
        *c = (char)tolower((unsigned char)*c);
    u32 size = gamedata_size(path);
    if (size == 0)
        return NULL;
    if ((size_t)size + 1024 > SCRIPTSTORE_ARENA) {
        log_warn("script", "%s: %u bytes, too big for the scripts arena (%d KB)", path,
                 (unsigned)size, SCRIPTSTORE_ARENA / 1024);
        return NULL;
    }
    if (s_count >= SCRIPTSTORE_MAX || arena_remaining(&s_arena) < size + 1024) {
        arena_reset(&s_arena); /* start again (see scriptstore.h) */
        s_count = 0;
    }
    size_t mark = arena_mark(&s_arena);
    const uint8_t *file = gamedata_load(path, &s_arena, NULL);
    LoadedScript *loaded = &s_loaded[s_count];
    if (!file || !parse(file, size, loaded)) {
        arena_rewind(&s_arena, mark);
        log_warn("script", "%s: not a compiled script this version reads", path);
        return NULL;
    }
    snprintf(loaded->name, sizeof loaded->name, "%s", name);
    s_count++;
    return loaded;
}

int scriptstore_local_index(const LoadedScript *script, char type, const char *name)
{
    int skip = type == 's'   ? 0
               : type == 'l' ? script->locals[0]
                             : script->locals[0] + script->locals[1];
    int count = type == 's'   ? script->locals[0]
                : type == 'l' ? script->locals[1]
                              : script->locals[2];
    const char *at = script->local_names;
    for (int i = 0; i < skip; i++)
        at += strlen(at) + 1;
    for (int i = 0; i < count; i++, at += strlen(at) + 1)
        if (strcasecmp(at, name) == 0)
            return i;
    return -1;
}

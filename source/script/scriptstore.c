#include <ctype.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "core/gamedata.h"
#include "core/log.h"
#include "script/scriptlocals.h"
#include "script/scriptstore.h"

#define GSC_HEADER 48
#define INDEX_SIZE (SCRIPTSTORE_MAX * 2) /* a power of two */

static Arena s_arena;
static LoadedScript s_loaded[SCRIPTSTORE_MAX];
static uint32_t s_hash[SCRIPTSTORE_MAX];
static uint16_t s_index[INDEX_SIZE]; /* loaded script + 1, by hash; 0: empty */
static int s_count;
static unsigned s_resets;
static ScriptSource s_source;
static unsigned s_copied, s_read;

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
bool scriptstore_parse(const void *data, size_t size, Arena *arena, LoadedScript *out)
{
    const uint8_t *file = data;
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
    const char **table = arena_alloc(arena, sizeof(char *) * (strings ? strings : 1), 4);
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

_Static_assert((INDEX_SIZE & (INDEX_SIZE - 1)) == 0, "the index's size is a power of two");

static int s_locked; /* runs going on: nothing loaded may go */

/* Where the loaded script is in the index, or the empty entry where it
 * would go. */
static uint32_t index_of(const char *name, uint32_t hash, const LoadedScript **found)
{
    uint32_t at = hash & (INDEX_SIZE - 1);
    for (; s_index[at]; at = (at + 1) & (INDEX_SIZE - 1)) {
        int i = s_index[at] - 1;
        if (s_hash[i] == hash && strcasecmp(s_loaded[i].name, name) == 0) {
            *found = &s_loaded[i];
            return at;
        }
    }
    *found = NULL;
    return at;
}

bool scriptstore_path(const char *name, char *path, size_t size)
{
    int n = snprintf(path, size, "scripts/%s.gsc", name);
    if (n < 0 || (size_t)n >= size || strlen(name) >= sizeof s_loaded[0].name)
        return false;
    for (char *c = path; *c; c++)
        *c = (char)tolower((unsigned char)*c);
    return true;
}

void scriptstore_set_source(ScriptSource source)
{
    s_source = source;
}

void scriptstore_counts(unsigned *copied, unsigned *read)
{
    *copied = s_copied;
    *read = s_read;
}

void scriptstore_lock(bool lock)
{
    s_locked += lock ? 1 : -1;
}

bool scriptstore_locked(void)
{
    return s_locked > 0;
}

/* Start again (see scriptstore.h). Every frame would mean the scripts in
 * use don't fit: say so now and then. */
static void drop_all(void)
{
    if (s_resets++ % 64 == 0)
        log_warn("script",
                 "the loaded scripts filled their room (%d scripts, %u KB): "
                 "loading again (%u times)",
                 s_count, (unsigned)(arena_mark(&s_arena) / 1024), s_resets);
    arena_reset(&s_arena);
    s_count = 0;
    memset(s_index, 0, sizeof s_index);
}

void scriptstore_reserve(int scripts, size_t bytes)
{
    if (s_locked || (s_count + scripts <= SCRIPTSTORE_MAX && arena_remaining(&s_arena) >= bytes))
        return;
    drop_all();
}

bool scriptstore_exists(const char *name)
{
    const LoadedScript *found;
    char path[64];
    index_of(name, scriptlocals_hash(name), &found);
    return found || (scriptstore_path(name, path, sizeof path) && gamedata_size(path) > 0);
}

const LoadedScript *scriptstore_get(const char *name)
{
    uint32_t hash = scriptlocals_hash(name);
    const LoadedScript *found;
    uint32_t at = index_of(name, hash, &found);
    if (found)
        return found;
    char path[64];
    if (!scriptstore_path(name, path, sizeof path))
        return NULL;
    uint32_t staged_size = 0;
    const void *staged = s_source ? s_source(name, hash, &staged_size) : NULL;
    u32 size = staged ? staged_size : gamedata_size(path);
    if (size == 0)
        return NULL;
    if ((size_t)size + 1024 > SCRIPTSTORE_ARENA) {
        log_warn("script", "%s: %u bytes, too big for the scripts arena (%d KB)", path,
                 (unsigned)size, SCRIPTSTORE_ARENA / 1024);
        return NULL;
    }
    if (s_count >= SCRIPTSTORE_MAX || arena_remaining(&s_arena) < size + 1024) {
        if (s_locked) {
            /* A script is running: its program can't go. (StartScript
             * starts it anyway: script/localscripts.h.) */
            log_info("script", "%s: no room to load it while a script runs (%d scripts loaded)",
                     name, s_count);
            return NULL;
        }
        drop_all();
        at = hash & (INDEX_SIZE - 1); /* where it goes in the emptied index */
    }
    size_t mark = arena_mark(&s_arena);
    uint8_t *file;
    if (staged) { /* the memory, not the card */
        file = arena_alloc(&s_arena, size, 32);
        if (file)
            memcpy(file, staged, size);
        s_copied++;
    } else {
        file = gamedata_load(path, &s_arena, NULL);
        s_read++;
        log_debug("script", "%s read from the pack", path);
    }
    LoadedScript *loaded = &s_loaded[s_count];
    if (!file || !scriptstore_parse(file, size, &s_arena, loaded)) {
        arena_rewind(&s_arena, mark);
        log_warn("script", "%s: not a compiled script this version reads", path);
        return NULL;
    }
    snprintf(loaded->name, sizeof loaded->name, "%s", name);
    s_hash[s_count] = hash;
    s_index[at] = (uint16_t)(s_count + 1);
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

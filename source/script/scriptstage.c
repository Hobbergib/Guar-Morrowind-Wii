#include <stdlib.h>
#include <strings.h>

#include "script/scriptstage.h"

static int by_name(const void *a, const void *b)
{
    const StagedScript *x = a, *y = b;
    if (x->hash != y->hash)
        return x->hash < y->hash ? -1 : 1;
    return strcasecmp(x->name, y->name);
}

static int by_position(const void *a, const void *b)
{
    const StagedScript *x = a, *y = b;
    if ((x->size == 0) != (y->size == 0))
        return x->size == 0 ? 1 : -1; /* the missing ones last */
    if (x->position != y->position)
        return x->position < y->position ? -1 : 1;
    return 0;
}

uint32_t scriptstage_plan(StagedScript *scripts, uint32_t count)
{
    if (count == 0)
        return 0;
    qsort(scripts, count, sizeof scripts[0], by_name);
    uint32_t kept = 1;
    for (uint32_t i = 1; i < count; i++)
        if (by_name(&scripts[i], &scripts[kept - 1]) != 0)
            scripts[kept++] = scripts[i];
    qsort(scripts, kept, sizeof scripts[0], by_position);
    return kept;
}

const void *scriptstage_find(const StagedScript *scripts, uint32_t count, const char *name,
                             uint32_t hash, uint32_t *size)
{
    for (uint32_t i = 0; i < count; i++) {
        const StagedScript *s = &scripts[i];
        if (s->hash == hash && s->file && strcasecmp(s->name, name) == 0) {
            *size = s->size;
            return s->file;
        }
    }
    return NULL;
}

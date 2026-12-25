#include <stdlib.h>
#include <string.h>

#include "script/scriptnames.h"

typedef struct Name {
    uint32_t key; /* segment << 26 | opcode */
    int takes;    /* values, or -1 */
    const char *name;
} Name;

static char *s_text;
static Name *s_names; /* sorted by key */
static int s_count;
static ScriptMissing s_missing[SCRIPTNAMES_MISSING];
static int s_missing_count;

static uint32_t key_of(int segment, uint32_t opcode)
{
    return (uint32_t)segment << 26 | (opcode & 0x3ffffffu);
}

static int by_key(const void *a, const void *b)
{
    uint32_t x = ((const Name *)a)->key, y = ((const Name *)b)->key;
    return x < y ? -1 : x > y;
}

void scriptnames_clear(void)
{
    free(s_text);
    free(s_names);
    s_text = NULL;
    s_names = NULL;
    s_count = 0;
    s_missing_count = 0;
}

bool scriptnames_load(char *text)
{
    scriptnames_clear();
    if (!text)
        return false;
    int lines = 1;
    for (const char *c = text; *c; c++)
        lines += *c == '\n';
    s_names = malloc(sizeof *s_names * (size_t)lines);
    if (!s_names) {
        free(text);
        return false;
    }
    s_text = text;
    /* "segment<TAB>opcode<TAB>name" a line, and for an instruction
     * "<TAB>how many values it takes" */
    for (char *line = text; line && *line;) {
        char *end = strchr(line, '\n');
        if (end)
            *end = '\0';
        char *rest;
        long segment = strtol(line, &rest, 10);
        if (*rest == '\t') {
            unsigned long opcode = strtoul(rest + 1, &rest, 16);
            if (*rest == '\t' && rest[1] && (segment == 3 || segment == 5)) {
                char *name = rest + 1, *takes = strchr(name, '\t');
                if (takes)
                    *takes++ = '\0';
                s_names[s_count++] = (Name){ key_of((int)segment, (uint32_t)opcode),
                                             takes ? (int)strtol(takes, NULL, 10) : -1, name };
            }
        }
        line = end ? end + 1 : NULL;
    }
    qsort(s_names, (size_t)s_count, sizeof *s_names, by_key);
    return s_count > 0;
}

static const Name *find(int segment, uint32_t opcode)
{
    Name want = { key_of(segment, opcode), 0, NULL };
    return s_count ? bsearch(&want, s_names, (size_t)s_count, sizeof *s_names, by_key) : NULL;
}

const char *scriptnames_find(int segment, uint32_t opcode)
{
    const Name *found = find(segment, opcode);
    return found ? found->name : NULL;
}

int scriptnames_takes(int segment, uint32_t opcode)
{
    const Name *found = find(segment, opcode);
    return found ? found->takes : -1;
}

void scriptnames_count_missing(int segment, uint32_t opcode)
{
    for (int i = 0; i < s_missing_count; i++) {
        if (s_missing[i].segment == segment && s_missing[i].opcode == opcode) {
            s_missing[i].count++;
            return;
        }
    }
    if (s_missing_count < SCRIPTNAMES_MISSING)
        s_missing[s_missing_count++] = (ScriptMissing){ segment, opcode, 1 };
}

static int by_count(const void *a, const void *b)
{
    const ScriptMissing *x = a, *y = b;
    if (x->count != y->count)
        return x->count > y->count ? -1 : 1;
    return x->opcode < y->opcode ? -1 : x->opcode > y->opcode;
}

int scriptnames_missing(ScriptMissing *out, int max)
{
    qsort(s_missing, (size_t)s_missing_count, sizeof s_missing[0], by_count);
    int n = s_missing_count < max ? s_missing_count : max;
    memcpy(out, s_missing, sizeof *out * (size_t)(n > 0 ? n : 0));
    return n;
}

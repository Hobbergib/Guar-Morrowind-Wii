/* Tests for script/scriptnames.c: functions' names, and missing ones counted. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "script/scriptnames.h"

static char *copy(const char *text)
{
    char *c = malloc(strlen(text) + 1);
    strcpy(c, text);
    return c;
}

int main(void)
{
    assert(!scriptnames_load(NULL));
    assert(!scriptnames_load(copy("")));
    assert(scriptnames_find(5, 0x2000317) == NULL);

    /* pack/functions.txt, as the converter writes it (sorted, but needn't be) */
    assert(scriptnames_load(copy("5\t0x200031a\tenable\n"
                                 "3\t0x20000\tsomething\t3\n"
                                 "5\t0x2000317\tenable\n"
                                 "bad line\n"
                                 "5\t0x2000076\tadditem")));
    assert(strcmp(scriptnames_find(5, 0x2000317), "enable") == 0);
    assert(strcmp(scriptnames_find(5, 0x200031a), "enable") == 0);
    assert(strcmp(scriptnames_find(5, 0x2000076), "additem") == 0); /* no newline at the end */
    assert(strcmp(scriptnames_find(3, 0x20000), "something") == 0);
    /* how many values an instruction takes; an older pack doesn't say */
    assert(scriptnames_takes(3, 0x20000) == 3 && scriptnames_takes(5, 0x2000317) == -1);
    assert(scriptnames_takes(5, 0x20000) == -1);
    assert(scriptnames_find(5, 0x20000) == NULL); /* another segment */
    assert(scriptnames_find(5, 0x2000318) == NULL);

    scriptnames_count_missing(5, 0x2000076);
    scriptnames_count_missing(5, 0x2000999);
    scriptnames_count_missing(5, 0x2000076);
    ScriptMissing m[4];
    assert(scriptnames_missing(m, 4) == 2);
    assert(m[0].opcode == 0x2000076 && m[0].count == 2 && m[0].segment == 5);
    assert(m[1].opcode == 0x2000999 && m[1].count == 1);
    assert(scriptnames_missing(m, 1) == 1);

    /* Only SCRIPTNAMES_MISSING are counted. */
    for (uint32_t i = 0; i < SCRIPTNAMES_MISSING + 10; i++)
        scriptnames_count_missing(5, 0x3000000 + i);
    ScriptMissing all[SCRIPTNAMES_MISSING + 10];
    assert(scriptnames_missing(all, SCRIPTNAMES_MISSING + 10) == SCRIPTNAMES_MISSING);
    assert(all[0].opcode == 0x2000076);

    scriptnames_clear();
    assert(scriptnames_find(5, 0x2000317) == NULL);
    printf("scriptnames: all tests passed\n");
    return 0;
}

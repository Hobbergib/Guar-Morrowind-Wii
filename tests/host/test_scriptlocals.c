/* Tests for script/scriptlocals.c: objects' script variables, kept. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "script/scriptlocals.h"

static uint32_t s_memory[16384];

int main(void)
{
    assert(!scriptlocals_init(s_memory, 10, 100)); /* the table doesn't fit */
    assert(scriptlocals_init(s_memory, sizeof s_memory, 64));
    int counts[3] = { 3, 2, 1 };
    ScriptInstance *a = scriptlocals_get(7, 0, "DoorScript", counts);
    assert(a && scriptlocals_count() == 1);
    ScriptLocalsView v;
    scriptlocals_view(a, &v);
    assert(v.count[0] == 3 && v.count[1] == 2 && v.count[2] == 1);
    assert(v.shorts[0] == 0 && v.longs[1] == 0 && v.floats[0] == 0.0f);
    assert(((uintptr_t)v.longs & 3) == 0 && ((uintptr_t)v.floats & 3) == 0);
    v.shorts[2] = -5;
    v.longs[1] = 123456;
    v.floats[0] = 1.5f;

    /* The same object again (any case of its script's name): the same variables. */
    ScriptInstance *again = scriptlocals_get(7, 0, "doorscript", counts);
    assert(again == a);
    scriptlocals_view(again, &v);
    assert(v.shorts[2] == -5 && v.longs[1] == 123456 && v.floats[0] == 1.5f);

    /* Another object, and the same number from another file, are others. */
    ScriptInstance *b = scriptlocals_get(7, 1, "DoorScript", counts);
    assert(b && b != a && scriptlocals_count() == 2);
    scriptlocals_view(b, &v);
    assert(v.shorts[2] == 0);

    /* A flag sticks. */
    a->flags |= SCRIPTLOCALS_INACTIVE;
    assert(scriptlocals_get(7, 0, "DoorScript", counts)->flags & SCRIPTLOCALS_INACTIVE);

    /* Another script on it: fresh variables, the error forgotten. */
    int other[3] = { 1, 0, 0 };
    ScriptInstance *c = scriptlocals_get(7, 0, "OtherScript", other);
    assert(c == a && !(c->flags & SCRIPTLOCALS_INACTIVE));
    scriptlocals_view(c, &v);
    assert(v.count[0] == 1 && v.shorts[0] == 0);

    /* Global scripts' variables. */
    ScriptLocalsView g;
    assert(scriptlocals_alloc(counts, &g) && g.count[1] == 2 && g.longs[1] == 0);

    /* Full: refused, never another's dropped (a free slot is kept). */
    for (uint32_t n = 100; n < 200; n++)
        scriptlocals_get(n, 0, "DoorScript", counts);
    assert(scriptlocals_count() == 63);
    assert(!scriptlocals_get(500, 0, "DoorScript", counts));
    assert(scriptlocals_get(7, 1, "DoorScript", counts) == b); /* still found */

    /* Out of variable space. */
    assert(scriptlocals_init(s_memory, scriptlocals_table_size(8) + 16, 8));
    int big[3] = { 0, 5, 0 };
    assert(!scriptlocals_get(1, 0, "Big", big));
    int small[3] = { 2, 1, 1 };
    assert(scriptlocals_get(1, 0, "Small", small)); /* 4 + 4 + 4 bytes */
    assert(scriptlocals_bytes_used() == 12);

    printf("scriptlocals: all tests passed\n");
    return 0;
}

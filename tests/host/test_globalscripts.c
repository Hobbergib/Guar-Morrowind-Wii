/* Tests for script/globalscripts.c: OpenMW's GlobalScripts. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "script/globalscripts.h"

static uint32_t s_locals[4096];
static GlobalScript s_table[8];

static char s_ran[256]; /* the names run, in order */

static bool record(const char *name, ScriptTarget *target, void *user)
{
    (void)user;
    strcat(s_ran, name);
    strcat(s_ran, " ");
    if (strcmp(name, "Bravo") == 0) {
        /* Starting scripts while they run: one later in the order runs in
         * this pass, one earlier doesn't. */
        int none[3] = { 0, 0, 0 };
        assert(globalscripts_add("charlie", none, NULL));
        assert(globalscripts_add("Aardvark", none, NULL));
    }
    if (strcmp(name, "Fails") == 0)
        return false;
    target->locals.longs[0]++;
    return true;
}

int main(void)
{
    assert(scriptlocals_init(s_locals, sizeof s_locals, 32));
    assert(!globalscripts_init(s_table, sizeof s_table[0] - 1));
    assert(globalscripts_init(s_table, sizeof s_table));
    assert(globalscripts_capacity() == 8);

    int counts[3] = { 1, 1, 1 };
    assert(globalscripts_add("Main", counts, NULL));
    assert(globalscripts_add("Bravo", counts, NULL));
    assert(globalscripts_add("Fails", counts, NULL));
    assert(globalscripts_count() == 3);
    assert(strcmp(globalscripts_at(0)->name, "Bravo") == 0); /* by name, any case */
    assert(strcmp(globalscripts_at(1)->name, "Fails") == 0);
    assert(globalscripts_running("main") && globalscripts_running("MAIN"));
    assert(!globalscripts_running("nothing"));

    globalscripts_run(record, NULL);
    assert(strcmp(s_ran, "Bravo charlie Fails Main ") == 0);
    assert(globalscripts_count() == 5);
    assert(!globalscripts_running("Fails")); /* a failed run stops it */
    assert(globalscripts_running("Aardvark"));
    assert(globalscripts_find("main")->target.locals.longs[0] == 1);

    s_ran[0] = '\0';
    globalscripts_run(record, NULL);
    assert(strcmp(s_ran, "Aardvark Bravo charlie Main ") == 0);
    assert(globalscripts_find("main")->target.locals.longs[0] == 2);

    /* Stopped: kept, with its variables; started again on a target, the
     * variables are as they were. */
    globalscripts_remove("Main");
    assert(!globalscripts_running("Main") && globalscripts_find("Main"));
    ScriptTarget t;
    memset(&t, 0, sizeof t);
    t.has_ref = true;
    snprintf(t.object, sizeof t.object, "fargoth");
    assert(globalscripts_add("main", counts, &t));
    GlobalScript *m = globalscripts_find("Main");
    assert(m->running && m->target.has_ref && strcmp(m->target.object, "fargoth") == 0);
    assert(m->target.locals.longs[0] == 2);
    /* Started while running: nothing changes, not even the target. */
    ScriptTarget other = t;
    snprintf(other.object, sizeof other.object, "other");
    assert(globalscripts_add("Main", counts, &other));
    assert(strcmp(globalscripts_find("Main")->target.object, "fargoth") == 0);

    /* Full: refused. */
    int none[3] = { 0, 0, 0 };
    assert(globalscripts_add("x1", none, NULL) && globalscripts_add("x2", none, NULL));
    assert(globalscripts_add("x3", none, NULL));
    assert(globalscripts_count() == 8);
    assert(!globalscripts_add("x4", none, NULL));
    assert(globalscripts_add("x1", none, NULL)); /* there already */

    /* A prefix comes first. */
    globalscripts_clear();
    assert(globalscripts_add("ab", none, NULL) && globalscripts_add("a", none, NULL));
    assert(strcmp(globalscripts_at(0)->name, "a") == 0);

    /* Started without its counts (it couldn't load while a script ran):
     * running at once, its variables when they're known. */
    assert(globalscripts_add("pending", NULL, NULL) && globalscripts_running("pending"));
    GlobalScript *p = globalscripts_find("pending");
    assert(p->locals_pending && p->target.locals.count[1] == 0);
    assert(globalscripts_take_locals(p, counts));
    assert(!p->locals_pending && p->target.locals.count[1] == 1);
    p->target.locals.longs[0] = 6;
    assert(globalscripts_take_locals(p, counts) && p->target.locals.longs[0] == 6); /* once */
    globalscripts_remove("pending");
    assert(globalscripts_add("pending", NULL, NULL)); /* again: its variables kept */
    assert(!p->locals_pending && p->target.locals.longs[0] == 6);

    /* IDs of up to 32 characters, as the ESM has them. */
    static const char k_long[] = "abcdefghijklmnopqrstuvwxyz_12345";
    _Static_assert(sizeof k_long == 33, "a 32-character ID");
    assert(globalscripts_add(k_long, none, NULL) && globalscripts_running(k_long));
    assert(!globalscripts_add("abcdefghijklmnopqrstuvwxyz_123456", none, NULL));

    printf("globalscripts: all tests passed\n");
    return 0;
}

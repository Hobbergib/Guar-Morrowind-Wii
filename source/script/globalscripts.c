#include <stdio.h>
#include <string.h>

#include "script/globalscripts.h"

static GlobalScript *s_scripts; /* sorted by name, any case */
static int s_count, s_capacity;

/* OpenMW's RefId order: Misc::StringUtils::ciLess (ASCII letters
 * lowercased, then byte by byte; a prefix first). */
static int compare(const char *a, const char *b)
{
    for (;; a++, b++) {
        unsigned char x = (unsigned char)*a, y = (unsigned char)*b;
        if (x >= 'A' && x <= 'Z')
            x = (unsigned char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z')
            y = (unsigned char)(y - 'A' + 'a');
        if (x != y || !x)
            return (int)x - (int)y;
    }
}

/* Where name is, or where it would go (*found false). */
static int position(const char *name, bool *found)
{
    int lo = 0, hi = s_count;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        int c = compare(s_scripts[mid].name, name);
        if (c == 0) {
            *found = true;
            return mid;
        }
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    *found = false;
    return lo;
}

bool globalscripts_init(void *memory, size_t size)
{
    s_scripts = memory;
    s_capacity = memory ? (int)(size / sizeof(GlobalScript)) : 0;
    s_count = 0;
    return s_capacity > 0;
}

void globalscripts_clear(void)
{
    s_count = 0;
}

GlobalScript *globalscripts_find(const char *name)
{
    bool found;
    int at = position(name, &found);
    return found ? &s_scripts[at] : NULL;
}

bool globalscripts_add(const char *name, const int counts[3], const ScriptTarget *target)
{
    bool found;
    int at = position(name, &found);
    if (found) {
        GlobalScript *g = &s_scripts[at];
        if (!g->running) {
            ScriptLocalsView locals = g->target.locals;
            if (target)
                g->target = *target;
            else
                memset(&g->target, 0, sizeof g->target);
            g->target.locals = locals; /* kept, as OpenMW keeps mLocals */
            g->running = true;
        }
        return true;
    }
    if (s_count >= s_capacity || strlen(name) >= sizeof s_scripts[0].name)
        return false;
    ScriptLocalsView locals;
    memset(&locals, 0, sizeof locals);
    if (counts && !scriptlocals_alloc(counts, &locals))
        return false;
    memmove(&s_scripts[at + 1], &s_scripts[at], sizeof s_scripts[0] * (size_t)(s_count - at));
    s_count++;
    GlobalScript *g = &s_scripts[at];
    memset(g, 0, sizeof *g);
    snprintf(g->name, sizeof g->name, "%s", name);
    if (target)
        g->target = *target;
    g->target.locals = locals;
    g->locals_pending = !counts;
    g->running = true;
    return true;
}

bool globalscripts_take_locals(GlobalScript *g, const int counts[3])
{
    if (!g->locals_pending)
        return true;
    if (!scriptlocals_alloc(counts, &g->target.locals))
        return false;
    g->locals_pending = false;
    return true;
}

void globalscripts_remove(const char *name)
{
    GlobalScript *g = globalscripts_find(name);
    if (g)
        g->running = false;
}

bool globalscripts_running(const char *name)
{
    GlobalScript *g = globalscripts_find(name);
    return g && g->running;
}

void globalscripts_run(GlobalScriptRun run, void *user)
{
    for (int i = 0; i < s_count; i++) {
        if (!s_scripts[i].running)
            continue;
        char name[sizeof s_scripts[0].name];
        snprintf(name, sizeof name, "%s", s_scripts[i].name);
        ScriptTarget target = s_scripts[i].target;
        bool ok = run(name, &target, user);
        /* Scripts started meanwhile may have moved it: find it again, and
         * go on after it, as iterating std::map would. */
        bool found;
        i = position(name, &found);
        if (!ok)
            s_scripts[i].running = false;
    }
}

int globalscripts_count(void)
{
    return s_count;
}

int globalscripts_capacity(void)
{
    return s_capacity;
}

GlobalScript *globalscripts_at(int index)
{
    return index >= 0 && index < s_count ? &s_scripts[index] : NULL;
}

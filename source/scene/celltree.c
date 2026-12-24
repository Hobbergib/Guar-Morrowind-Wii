#include <string.h>

#include "core/log.h"
#include "scene/celltree.h"
#include "scene/gcl.h"

_Static_assert(sizeof(CellSolid) == 4, "a .gcl solid object is 4 bytes");

#define FOUND_MAX   1024
#define LINE_MARGIN 1.0f /* units more round each box a line may meet */

static CellSolid s_found[FOUND_MAX];
static bool s_full_warned;

bool celltree_open(Cell *c)
{
    c->tree = NULL;
    c->moved_count = 0;
    u32 at = c->header->solids_offset;
    if (!at)
        return true; /* nothing solid in it */
    if ((at & 3) || at > c->file_size || c->file_size - at < sizeof(GclTree))
        return false;
    const GclTree *t = (const GclTree *)(c->file + at);
    u32 size = (u32)c->file_size;
    if (t->nodes > size || t->node_count > (size - t->nodes) / sizeof(BoxNode) ||
        t->solids > size || t->solid_count > (size - t->solids) / sizeof(CellSolid) ||
        ((t->nodes | t->solids) & 1) || !(t->scale > 0.0f) ||
        !boxtree_valid((const BoxNode *)(c->file + t->nodes), t->node_count, t->solid_count))
        return false;
    const CellSolid *solids = (const CellSolid *)(c->file + t->solids);
    for (u32 i = 0; i < t->solid_count; i++)
        if (solids[i].ref >= c->ref_count || solids[i].model >= c->model_count)
            return false;
    c->tree = t;
    return true;
}

void celltree_moved(Cell *c, u32 ref)
{
    for (int i = 0; i < c->moved_count; i++)
        if (c->moved_solids[i].ref == ref)
            return;
    if (c->moved_count == CELL_MOVED_SOLIDS) {
        if (!s_full_warned)
            log_warn("cell", "more than %d solid objects moved in one cell: some don't collide",
                     CELL_MOVED_SOLIDS);
        s_full_warned = true;
        return;
    }
    int model = cell_ref_model(c, ref);
    if (model >= 0)
        c->moved_solids[c->moved_count++] = (CellSolid){ (u16)ref, (u16)model };
}

/* One more in s_found, kept in the objects' order, each once. */
static int add(int count, const CellSolid *s)
{
    int at = count;
    while (at > 0 && s_found[at - 1].ref > s->ref)
        at--;
    if ((at > 0 && s_found[at - 1].ref == s->ref) || count == FOUND_MAX)
        return count;
    memmove(&s_found[at + 1], &s_found[at], sizeof s_found[0] * (size_t)(count - at));
    s_found[at] = *s;
    return count + 1;
}

int celltree_near(const Cell *c, const f32 lo[3], const f32 hi[3], const CellSolid **out)
{
    int n = 0;
    *out = s_found;
    const GclTree *t = c->tree;
    if (t) {
        const CellSolid *solids = (const CellSolid *)(c->file + t->solids);
        f32 by = 1.0f / t->scale, steps_lo[3], steps_hi[3];
        for (int k = 0; k < 3; k++) {
            steps_lo[k] = (lo[k] - t->center[k]) * by;
            steps_hi[k] = (hi[k] - t->center[k]) * by;
        }
        BoxWalk walk;
        boxwalk_start(&walk, (const BoxNode *)(c->file + t->nodes), steps_lo, steps_hi);
        for (const BoxNode *leaf; (leaf = boxwalk_next(&walk));)
            for (u32 i = 0; i < leaf->count; i++)
                n = add(n, &solids[leaf->first + i]);
    }
    for (int i = 0; i < c->moved_count; i++)
        n = add(n, &c->moved_solids[i]);
    if (n == FOUND_MAX && !s_full_warned) {
        s_full_warned = true;
        log_warn("cell", "more than %d solid objects in one place: some don't collide", FOUND_MAX);
    }
    return n;
}

void celltree_line(CellLine *l, const Cell *c, const f32 from[3], const f32 dir[3], f32 max)
{
    l->cell = c;
    l->at = c->moved_solids;
    l->left = c->moved_count;
    l->walk.top = 0;
    const GclTree *t = c->tree;
    if (!t)
        return;
    f32 by = 1.0f / t->scale, start[3], way[3];
    for (int k = 0; k < 3; k++) {
        start[k] = (from[k] - t->center[k]) * by;
        way[k] = dir[k] * by;
    }
    linewalk_start(&l->walk, (const BoxNode *)(c->file + t->nodes), start, way,
                   1.0f + LINE_MARGIN * by, max);
}

const CellSolid *celltree_next(CellLine *l, const f32 *max)
{
    if (!l->left) {
        l->walk.max = *max;
        const BoxNode *leaf = linewalk_next(&l->walk);
        if (!leaf)
            return NULL;
        l->at = (const CellSolid *)(l->cell->file + l->cell->tree->solids) + leaf->first;
        l->left = leaf->count;
    }
    l->left--;
    return l->at++;
}

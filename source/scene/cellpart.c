#include <string.h>

#include "scene/cellpart.h"
#include "scene/gcl.h"

/* A file written from its start on. */
typedef struct Part {
    u8 *out;
    u32 room, used;
    bool full;
} Part;

/* Room for a table, all zeros: where it is in the file. */
static u32 add(Part *p, u32 size)
{
    const u32 at = p->used;
    if (size > p->room - at) {
        p->full = true;
        return 0;
    }
    p->used += (size + 3) & ~3u;
    if (p->used > p->room)
        p->used = p->room;
    return at;
}

/* One of the cell file's texts, if it has it: 0 is none. */
static u32 copy_text(Part *p, const Cell *c, u32 offset)
{
    const char *text = offset ? cell_string(c, offset) : NULL;
    if (!text)
        return 0;
    const u32 size = (u32)strlen(text) + 1, at = add(p, size);
    if (!p->full)
        memcpy(p->out + at, text, size);
    return at;
}

/* A table with its count before it: where its one entry goes. */
static void *add_counted(Part *p, u32 size, u32 *offset)
{
    *offset = add(p, 8 + size);
    *(u32 *)(p->out + *offset) = 1;
    return p->out + *offset + 8;
}

static const GclScripted *script_of(const Cell *c, u32 r)
{
    for (u32 k = 0; k < c->scripted_count; k++)
        if (c->scripted[k].ref == r)
            return &c->scripted[k];
    return NULL;
}

u32 cellpart_write(const Cell *c, u32 i, void *out, u32 room)
{
    const GclActor *actor = &c->actors[i];
    const u32 r = actor->ref, packages = actor->package_count;
    const int model = cell_ref_model(c, r);
    const GclScripted *script = script_of(c, r);
    const u32 tables = sizeof(GclHeader) + sizeof(GclModel) + sizeof(GclRef) + sizeof(GclRefId) +
                       sizeof(GclRefName) + 8 + sizeof(GclScripted) + 8 + sizeof(GclActor) +
                       sizeof(u32) + packages * sizeof(GclPackage);
    if (model < 0 || room < tables)
        return 0;
    Part p = { out, room & ~3u, 0, false };
    memset(out, 0, room);

    GclHeader *h = out;
    memcpy(h->magic, c->header->magic, sizeof h->magic);
    h->version = c->header->version;
    add(&p, sizeof *h);
    h->model_count = h->ref_count = 1;
    h->models_offset = add(&p, sizeof(GclModel));
    h->refs_offset = add(&p, sizeof(GclRef));
    h->ids_offset = add(&p, sizeof(GclRefId));
    GclModel *m = (GclModel *)(p.out + h->models_offset);
    m->ref_count = 1;
    GclRef *ref = (GclRef *)(p.out + h->refs_offset);
    *ref = c->file_refs[r];
    for (int k = 0; k < 8; k++)
        ref->lights[k] = NO_LIGHT; /* those of the cell it's in, once it's there */
    *(GclRefId *)(p.out + h->ids_offset) = c->ref_ids[r];
    GclRefName *name = NULL;
    if (c->ref_names) {
        h->names_offset = add(&p, sizeof(GclRefName));
        name = (GclRefName *)(p.out + h->names_offset);
        name->hash = c->ref_names[r].hash;
    }
    GclScripted *s = NULL;
    if (script) {
        s = add_counted(&p, sizeof *s, &h->scripts_offset);
        *s = *script;
        s->ref = 0;
    }
    GclActor *a = add_counted(&p, sizeof *a, &h->actors_offset);
    *a = *actor;
    a->ref = 0;
    a->packages = packages ? add(&p, packages * sizeof(GclPackage)) : 0;
    GclPackage *own = (GclPackage *)(p.out + a->packages);
    if (packages)
        memcpy(own, c->file + actor->packages, packages * sizeof(GclPackage));
    u32 *called = NULL;
    if (c->actor_names) {
        const u32 at = add(&p, sizeof *called);
        *(u32 *)(p.out + h->actors_offset + 4) = at;
        called = (u32 *)(p.out + at);
    }

    /* The tables are in: the texts, as far as there's room. */
    m->name_offset = copy_text(&p, c, c->model_table[model].name_offset);
    if (name)
        name->name = copy_text(&p, c, c->ref_names[r].name);
    if (called)
        *called = copy_text(&p, c, c->actor_names[i]);
    if (s) {
        s->object = copy_text(&p, c, script->object);
        s->script = copy_text(&p, c, script->script);
    }
    for (u32 k = 0; k < packages; k++) {
        own[k].target = copy_text(&p, c, own[k].target);
        own[k].cell = copy_text(&p, c, own[k].cell);
    }
    return p.full ? 0 : p.used;
}

void cellpart_set_interior(void *file, bool interior)
{
    GclHeader *h = file;
    h->flags = interior ? GCL_FLAG_INTERIOR : 0;
}

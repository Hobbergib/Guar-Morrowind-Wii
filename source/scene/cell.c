#include <math.h>
#include <string.h>

#include "core/gamedata.h"
#include "core/log.h"
#include "scene/cell.h"

#define GCL_FLAG_INTERIOR     0x0001
#define GCL_FLAG_HAS_ENTRANCE 0x0002
#define GCL_FLAG_HAS_LIGHTING 0x0004

/* Different textures one cell can use; the busiest cells use a few hundred. */
#define TEXTURE_CACHE_SIZE 1024

/* The file layout, big-endian like the Wii, so these overlay the file. */
struct GclHeader {
    char magic[4];
    u16 version;
    u16 flags;
    u32 model_count;
    u32 ref_count;
    u32 models_offset;
    u32 refs_offset;
    u8 ambient[4];
    u8 sunlight[4];
    u8 fog[4];
    f32 fog_density;
    f32 bounds_min[3];
    f32 bounds_max[3];
    f32 start[3];
    f32 start_yaw;
    u8 reserved[16];
};

struct GclModel {
    u32 name_offset;
    u32 first_ref;
    u32 ref_count;
    u32 reserved;
};

struct GclRef {
    f32 matrix[3][4]; /* rotation x scale, then translation: a GX Mtx */
    f32 center[3];    /* bounding sphere, in world space */
    f32 radius;
};

_Static_assert(sizeof(struct GclHeader) == 96, "the .gcl header is 96 bytes");
_Static_assert(sizeof(struct GclModel) == 16, "a .gcl model entry is 16 bytes");
_Static_assert(sizeof(struct GclRef) == 64, "a .gcl reference is 64 bytes");

static bool fail(const char *name, const char *why)
{
    log_warn("cell", "%s: %s", name, why);
    return false;
}

static bool in_file(const Cell *c, u32 offset, u32 size)
{
    return offset <= c->file_size && size <= c->file_size - offset;
}

bool cell_load(Cell *c, const char *pack_name, Arena *arena)
{
    memset(c, 0, sizeof *c);
    c->file = gamedata_load(pack_name, arena, &c->file_size);
    if (!c->file)
        return fail(pack_name, "can't read it (missing, or too big for the arena)");
    const GclHeader *h = (const GclHeader *)c->file;
    if (c->file_size < sizeof *h || memcmp(h->magic, "GCEL", 4) != 0)
        return fail(pack_name, "not a .gcl file");
    if (h->version != 1)
        return fail(pack_name, "unsupported .gcl version (build the pack again)");
    if (!in_file(c, h->models_offset, h->model_count * (u32)sizeof(GclModel)) ||
        !in_file(c, h->refs_offset, h->ref_count * (u32)sizeof(GclRef)) || (h->refs_offset & 3))
        return fail(pack_name, "damaged (a table is outside the file)");
    c->header = h;
    c->model_table = (const GclModel *)(c->file + h->models_offset);
    c->refs = (const GclRef *)(c->file + h->refs_offset);
    c->ref_count = h->ref_count;
    c->model_count = (int)h->model_count;

    c->models = arena_alloc(arena, sizeof(Model) * (size_t)(c->model_count + 1), 32);
    c->model_loaded = arena_alloc(arena, (size_t)c->model_count + 1, 1);
    TextureCache cache;
    if (!c->models || !c->model_loaded || !texture_cache_init(&cache, arena, TEXTURE_CACHE_SIZE))
        return fail(pack_name, "no room in the arena for its tables");

    for (int i = 0; i < c->model_count; i++) {
        const GclModel *m = &c->model_table[i];
        c->model_loaded[i] = false;
        if (m->first_ref > c->ref_count || m->ref_count > c->ref_count - m->first_ref ||
            m->name_offset >= c->file_size ||
            !memchr(c->file + m->name_offset, '\0', c->file_size - m->name_offset)) {
            c->models_failed++;
            log_warn("cell", "%s: model %d's entry is damaged", pack_name, i);
            continue;
        }
        const char *name = (const char *)c->file + m->name_offset;
        c->model_loaded[i] = model_load(&c->models[i], name, arena, &cache);
        if (c->model_loaded[i])
            c->missing_textures += c->models[i].missing_textures;
        else
            c->models_failed++;
    }
    return true;
}

bool cell_is_interior(const Cell *c)
{
    return c->header && (c->header->flags & GCL_FLAG_INTERIOR);
}

void cell_start(const Cell *c, guVector *position, f32 *yaw)
{
    const GclHeader *h = c->header;
    position->x = h->start[0];
    position->y = h->start[1];
    position->z = h->start[2];
    *yaw = h->start_yaw;
}

bool cell_lighting(const Cell *c, GXColor *ambient, GXColor *light, guVector *toward_light)
{
    const GclHeader *h = c->header;
    if (!h || !(h->flags & GCL_FLAG_HAS_LIGHTING))
        return false;
    *ambient = (GXColor){ h->ambient[0], h->ambient[1], h->ambient[2], 255 };
    *light = (GXColor){ h->sunlight[0], h->sunlight[1], h->sunlight[2], 255 };
    /* OpenMW's interior sun direction, "what Morrowind uses"
     * (RenderingManager::configureAmbient): (-1, 45 degrees, 45 degrees)
     * read as a vector, in radians. */
    *toward_light = (guVector){ -1.0f, 0.785398f, 0.785398f };
    return true;
}

void cell_draw(const Cell *c, Mtx view, const Frustum *f, CellDrawStats *stats)
{
    memset(stats, 0, sizeof *stats);
    if (!c->header)
        return;
    /* A sphere is outside a side plane (through the eye) when its center is
     * more than its radius past it: |x| > depth x tan + radius x sqrt(1 + tan^2). */
    f32 kx = sqrtf(1.0f + f->tan_half_x * f->tan_half_x);
    f32 ky = sqrtf(1.0f + f->tan_half_y * f->tan_half_y);

    /* Two passes over the same objects: solid batches, then blended ones. */
    for (int pass = MODEL_PASS_SOLID; pass <= MODEL_PASS_BLENDED; pass++) {
        bool first_pass = pass == MODEL_PASS_SOLID;
        for (int i = 0; i < c->model_count; i++) {
            if (!c->model_loaded[i])
                continue;
            const Model *model = &c->models[i];
            if (!first_pass && !model_has_pass(model, MODEL_PASS_BLENDED))
                continue;
            u32 triangles = model_triangle_count(model);
            const GclModel *m = &c->model_table[i];
            for (u32 r = m->first_ref; r < m->first_ref + m->ref_count; r++) {
                const GclRef *ref = &c->refs[r];
                const f32 *p = ref->center;
                f32 x = view[0][0] * p[0] + view[0][1] * p[1] + view[0][2] * p[2] + view[0][3];
                f32 y = view[1][0] * p[0] + view[1][1] * p[1] + view[1][2] * p[2] + view[1][3];
                f32 depth =
                    -(view[2][0] * p[0] + view[2][1] * p[1] + view[2][2] * p[2] + view[2][3]);
                f32 radius = ref->radius;
                if (depth + radius < f->near || depth - radius > f->far ||
                    fabsf(x) > depth * f->tan_half_x + radius * kx ||
                    fabsf(y) > depth * f->tan_half_y + radius * ky) {
                    stats->culled += first_pass;
                    continue;
                }
                model_draw_pass(model, view, (f32(*)[4])ref->matrix, (ModelPass)pass);
                if (first_pass) {
                    stats->drawn++;
                    stats->triangles += triangles;
                }
            }
        }
    }
}

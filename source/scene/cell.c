#include <math.h>
#include <string.h>

#include "core/checksum.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "scene/assets.h"
#include "scene/cell.h"
#include "scene/wireframe.h"

#define GCL_FLAG_INTERIOR     0x0001
#define GCL_FLAG_HAS_ENTRANCE 0x0002
#define GCL_FLAG_HAS_LIGHTING 0x0004
#define GCL_FLAG_SNOWY        0x0008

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
    u32 light_count;
    u32 lights_offset;
    u8 reserved[8];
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
    u16 lights[8]; /* the cell light in each GX light slot, or NO_LIGHT */
};

struct GclLight {
    f32 position[3];
    f32 reach;
    f32 attenuation[3]; /* constant, linear, quadratic */
    u8 color[4];
    u16 flags;
    u8 slot; /* 0-6: GX_LIGHT0-6 */
    u8 reserved[13];
};

#define NO_LIGHT    0xFFFF
#define POINT_SLOTS 7 /* GX_LIGHT7 is the sun's (scene/model.c) */

_Static_assert(sizeof(struct GclHeader) == 96, "the .gcl header is 96 bytes");
_Static_assert(sizeof(struct GclModel) == 16, "a .gcl model entry is 16 bytes");
_Static_assert(sizeof(struct GclRef) == 80, "a .gcl reference is 80 bytes");
_Static_assert(sizeof(struct GclLight) == 48, "a .gcl light is 48 bytes");

static bool fail(const char *name, const char *why)
{
    log_warn("cell", "%s: %s", name, why);
    return false;
}

static bool in_file(const Cell *c, u32 offset, u32 size)
{
    return offset <= c->file_size && size <= c->file_size - offset;
}

static const char *model_name(const Cell *c, int i)
{
    return (const char *)c->file + c->model_table[i].name_offset;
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
    if (h->version != 2)
        return fail(pack_name, "unsupported .gcl version (build the pack again)");
    if (!in_file(c, h->models_offset, h->model_count * (u32)sizeof(GclModel)) ||
        !in_file(c, h->refs_offset, h->ref_count * (u32)sizeof(GclRef)) ||
        !in_file(c, h->lights_offset, h->light_count * (u32)sizeof(GclLight)) ||
        ((h->refs_offset | h->lights_offset) & 3))
        return fail(pack_name, "damaged (a table is outside the file)");
    c->header = h;
    c->model_table = (const GclModel *)(c->file + h->models_offset);
    c->refs = (const GclRef *)(c->file + h->refs_offset);
    c->ref_count = h->ref_count;
    c->model_count = (int)h->model_count;
    c->lights = (const GclLight *)(c->file + h->lights_offset);
    c->light_count = h->light_count;
    c->light_objs = arena_alloc(arena, sizeof(GXLightObj) * (c->light_count + 1), 32);
    c->model_ids = arena_alloc(arena, sizeof(AssetId) * (size_t)(c->model_count + 1), 4);
    if (!c->light_objs || !c->model_ids) {
        c->header = NULL;
        return fail(pack_name, "no room in the arena for its tables");
    }
    for (u32 i = 0; i < c->light_count; i++) {
        if (c->lights[i].slot >= POINT_SLOTS) {
            c->header = NULL;
            return fail(pack_name, "damaged (a light has no valid slot)");
        }
    }

    /* The asset cache reads the models in pack order (scene/assets.h). */
    for (int i = 0; i < c->model_count; i++) {
        const GclModel *m = &c->model_table[i];
        c->model_ids[i] = ASSET_NONE;
        if (m->first_ref > c->ref_count || m->ref_count > c->ref_count - m->first_ref ||
            m->name_offset >= c->file_size ||
            !memchr(c->file + m->name_offset, '\0', c->file_size - m->name_offset)) {
            log_warn("cell", "%s: model %d's entry is damaged", pack_name, i);
            continue;
        }
        c->model_ids[i] = assets_want_model(model_name(c, i), pack_name);
    }
    c->checksum = checksum_add(CHECKSUM_START, c->file, c->file_size);
    return true;
}

bool cell_assets_complete(const Cell *c)
{
    return !c->header || assets_all_complete(c->model_ids, c->model_count);
}

void cell_count_failures(Cell *c)
{
    c->models_failed = 0;
    c->missing_textures = 0;
    for (int i = 0; i < c->model_count; i++) {
        if (assets_failed(c->model_ids[i]))
            c->models_failed++;
        else
            c->missing_textures += assets_missing_textures(c->model_ids[i]);
    }
}

void cell_release(Cell *c)
{
    if (c->header)
        assets_release_all(c->model_ids, c->model_count);
}

bool cell_intact(const Cell *c)
{
    return !c->header || checksum_add(CHECKSUM_START, c->file, c->file_size) == c->checksum;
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

u32 cell_triangles(const Cell *c)
{
    u32 total = 0;
    for (int i = 0; c->header && i < c->model_count; i++) {
        const Model *model = assets_model(c->model_ids[i]);
        if (model)
            total += model_triangle_count(model) * c->model_table[i].ref_count;
    }
    return total;
}

bool cell_snowy(const Cell *c)
{
    return c->header && (c->header->flags & GCL_FLAG_SNOWY);
}

bool cell_fog(const Cell *c, GXColor *color, f32 *density)
{
    const GclHeader *h = c->header;
    if (!h || !(h->flags & GCL_FLAG_HAS_LIGHTING))
        return false;
    *color = (GXColor){ h->fog[0], h->fog[1], h->fog[2], 255 };
    *density = h->fog_density < 0.0f ? 0.0f : h->fog_density > 1.0f ? 1.0f : h->fog_density;
    return true;
}

/* Each frame: the cell's lights in view space, ready to load into a slot.
 * Attenuation is 1 / (k0 + k1 d + k2 d^2), as OpenMW's fixed-function
 * lights; the angle term is 1, so a spot light acts as a point light. */
static void prepare_lights(const Cell *c, Mtx view)
{
    for (u32 i = 0; i < c->light_count; i++) {
        const GclLight *l = &c->lights[i];
        guVector world = { l->position[0], l->position[1], l->position[2] }, eye;
        guVecMultiply(view, &world, &eye);
        GXLightObj *obj = &c->light_objs[i];
        GX_InitLightPos(obj, eye.x, eye.y, eye.z);
        GX_InitLightDir(obj, 0.0f, 0.0f, -1.0f);
        GX_InitLightColor(obj, (GXColor){ l->color[0], l->color[1], l->color[2], 255 });
        GX_InitLightAttn(obj, 1.0f, 0.0f, 0.0f, l->attenuation[0], l->attenuation[1],
                         l->attenuation[2]);
    }
}

/* Which light each GX slot holds this frame: lights are in view space, so
 * each frame loads them again, but only once across cells and passes. */
static struct {
    const Cell *cell;
    u16 light;
} s_slot_holds[POINT_SLOTS];

void cell_begin_frame(void)
{
    memset(s_slot_holds, 0, sizeof s_slot_holds);
}

bool frustum_sees(const Frustum *f, Mtx view, const f32 p[3], f32 radius)
{
    /* Outside a side plane when the center is more than the radius past
     * it: |x| > depth x tan + radius x sqrt(1 + tan^2). */
    f32 x = view[0][0] * p[0] + view[0][1] * p[1] + view[0][2] * p[2] + view[0][3];
    f32 y = view[1][0] * p[0] + view[1][1] * p[1] + view[1][2] * p[2] + view[1][3];
    f32 depth = -(view[2][0] * p[0] + view[2][1] * p[1] + view[2][2] * p[2] + view[2][3]);
    f32 kx = sqrtf(1.0f + f->tan_half_x * f->tan_half_x);
    f32 ky = sqrtf(1.0f + f->tan_half_y * f->tan_half_y);
    return !(depth + radius < f->near || depth - radius > f->far ||
             fabsf(x) > depth * f->tan_half_x + radius * kx ||
             fabsf(y) > depth * f->tan_half_y + radius * ky);
}

/* The sides clipping needs: the view's tangents widened by the guard band,
 * and sqrt(1 + tan^2) for each (a sphere's distance past a side). */
typedef struct ClipSides {
    f32 tx, ty, kx, ky;
} ClipSides;

static ClipSides clip_sides(const Frustum *f)
{
    ClipSides s;
    s.tx = f->tan_half_x * f->guard;
    s.ty = f->tan_half_y * f->guard;
    s.kx = sqrtf(1.0f + s.tx * s.tx);
    s.ky = sqrtf(1.0f + s.ty * s.ty);
    return s;
}

/* A sphere in view space (x, y, depth) is inside what the GPU draws
 * without clipping. The near plane always clips: behind it, positions
 * divide by a negative depth and come out wild. */
static bool inside_clip(const Frustum *f, const ClipSides *s, f32 x, f32 y, f32 depth, f32 radius)
{
    return depth - radius > f->near && depth + radius < f->clip_far &&
           fabsf(x) + radius * s->kx < depth * s->tx && fabsf(y) + radius * s->ky < depth * s->ty;
}

bool frustum_contains(const Frustum *f, Mtx view, const f32 p[3], f32 radius)
{
    f32 x = view[0][0] * p[0] + view[0][1] * p[1] + view[0][2] * p[2] + view[0][3];
    f32 y = view[1][0] * p[0] + view[1][1] * p[1] + view[1][2] * p[2] + view[1][3];
    f32 depth = -(view[2][0] * p[0] + view[2][1] * p[1] + view[2][2] * p[2] + view[2][3]);
    ClipSides sides = clip_sides(f);
    return inside_clip(f, &sides, x, y, depth, radius);
}

void cell_draw(const Cell *c, Mtx view, const Frustum *f, ModelPass pass, CellDrawStats *stats)
{
    bool wireframe = model_wireframe_wanted();
    int max_lights = model_point_lights_max();
    bool culling = model_culling_wanted();
    if (!c->header || (wireframe && pass != MODEL_PASS_SOLID))
        return;
    if (pass == MODEL_PASS_SOLID)
        prepare_lights(c, view);
    /* A sphere is outside a side plane (through the eye) when its center is
     * more than its radius past it: |x| > depth x tan + radius x sqrt(1 + tan^2). */
    f32 kx = sqrtf(1.0f + f->tan_half_x * f->tan_half_x);
    f32 ky = sqrtf(1.0f + f->tan_half_y * f->tan_half_y);
    ClipSides sides = clip_sides(f);

    bool first_pass = pass == MODEL_PASS_SOLID;
    for (int i = 0; i < c->model_count; i++) {
        const Model *model = assets_model(c->model_ids[i]);
        if (!model)
            continue;
        u8 *lines = NULL; /* wireframe: made when a copy is first in view */
        u32 lines_size = 0;
        if (!first_pass && !model_has_pass(model, MODEL_PASS_BLENDED))
            continue;
        u32 triangles = model_triangle_count(model);
        const GclModel *m = &c->model_table[i];
        for (u32 r = m->first_ref; r < m->first_ref + m->ref_count; r++) {
            const GclRef *ref = &c->refs[r];
            const f32 *p = ref->center;
            f32 x = view[0][0] * p[0] + view[0][1] * p[1] + view[0][2] * p[2] + view[0][3];
            f32 y = view[1][0] * p[0] + view[1][1] * p[1] + view[1][2] * p[2] + view[1][3];
            f32 depth = -(view[2][0] * p[0] + view[2][1] * p[1] + view[2][2] * p[2] + view[2][3]);
            f32 radius = ref->radius;
            if (culling && (depth + radius < f->near || depth - radius > f->far ||
                            fabsf(x) > depth * f->tan_half_x + radius * kx ||
                            fabsf(y) > depth * f->tan_half_y + radius * ky)) {
                stats->culled += first_pass;
                continue;
            }
            /* Wholly inside the view (or its guard band): nothing for the
             * GPU to clip. */
            bool clip = !inside_clip(f, &sides, x, y, depth, radius);
            model_set_clipping(clip);
            if (wireframe) {
                if (!lines &&
                    !wireframe_lines(model, assets_key(c->model_ids[i]), &lines, &lines_size))
                    break; /* no room this frame */
                model_draw_wireframe(model, lines, lines_size, view, (f32(*)[4])ref->matrix);
                stats->drawn++;
                stats->triangles += triangles;
                continue;
            }
            u8 mask = 0;
            int lights = 0;
            for (int s = 0; lights < max_lights && s < POINT_SLOTS; s++) {
                u16 light = ref->lights[s];
                if (light >= c->light_count)
                    continue;
                if (s_slot_holds[s].cell != c || s_slot_holds[s].light != light) {
                    GX_LoadLightObj(&c->light_objs[light], (u8)(GX_LIGHT0 << s));
                    s_slot_holds[s].cell = c;
                    s_slot_holds[s].light = light;
                    stats->light_loads++;
                }
                mask |= (u8)(GX_LIGHT0 << s);
                lights++;
            }
            model_set_point_lights(mask);
            model_draw_pass(model, view, (f32(*)[4])ref->matrix, pass);
            if (first_pass) {
                stats->drawn++;
                stats->triangles += triangles;
                stats->clipped_triangles += clip ? triangles : 0;
                stats->lit_triangles += triangles * (u32)lights;
            }
        }
    }
}

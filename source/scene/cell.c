#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "core/checksum.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "scene/actors.h"
#include "scene/assets.h"
#include "scene/cell.h"
#include "scene/celltree.h"
#include "scene/gcl.h"
#include "scene/wireframe.h"

static bool fail(const char *name, const char *why)
{
    log_warn("cell", "%s: %s", name, why);
    return false;
}

static bool in_file(const Cell *c, u32 offset, u32 size)
{
    return offset <= c->file_size && size <= c->file_size - offset;
}

/* A table of count entries of size bytes at offset is in the file (the
 * count checked first, so a damaged one can't wrap the multiplication). */
static bool table_in_file(const Cell *c, u32 offset, u32 count, u32 size)
{
    return count <= c->file_size / size && in_file(c, offset, count * size);
}

static const char *model_name(const Cell *c, int i)
{
    return (const char *)c->file + c->model_table[i].name_offset;
}

#define CELL_UNITS 8192 /* an exterior cell's side */

/* The cell a file is of ("cells/ext/-2,-9.gcl"). */
static void exterior_of(const char *pack_name, int *x, int *y)
{
    const char *name = strrchr(pack_name, '/');
    char *end;
    *x = (int)strtol(name ? name + 1 : pack_name, &end, 10);
    *y = *end == ',' ? (int)strtol(end + 1, NULL, 10) : 0;
}

/* A creature's or NPC's entry: numbers that can be used, and packages
 * inside the file. Any scale, as OpenMW takes any XSCL (0: placed, but not
 * seen). */
static bool actor_valid(const Cell *c, const GclActor *a)
{
    const f32 *speeds = &a->walk; /* four of them, then the stride */
    bool sane = a->ref < c->ref_count && isfinite(a->scale) && isfinite(a->fall);
    for (int k = 0; k < 3; k++)
        sane = sane && isfinite(a->half[k]) && a->half[k] >= 0.0f && isfinite(a->offset[k]);
    for (int k = 0; k < 5; k++)
        sane = sane && isfinite(speeds[k]);
    if (!sane || !a->package_count)
        return sane;
    if ((a->packages & 3) ||
        !table_in_file(c, a->packages, a->package_count, (u32)sizeof(GclPackage)))
        return false;
    const GclPackage *p = (const GclPackage *)(c->file + a->packages);
    for (int i = 0; i < a->package_count; i++)
        if (!isfinite(p[i].position[0]) || !isfinite(p[i].position[1]) ||
            !isfinite(p[i].position[2]) || (p[i].target && !cell_string(c, p[i].target)) ||
            (p[i].cell && !cell_string(c, p[i].cell)))
            return false;
    return true;
}

bool cell_load(Cell *c, const char *pack_name, Arena *arena)
{
    size_t size;
    memset(c, 0, sizeof *c);
    void *file = gamedata_load(pack_name, arena, &size);
    return file ? cell_open(c, pack_name, file, size, arena)
                : fail(pack_name, "can't read it (missing, or too big for the arena)");
}

bool cell_open(Cell *c, const char *pack_name, void *file, size_t size, Arena *arena)
{
    memset(c, 0, sizeof *c);
    c->file = file;
    c->file_size = size;
    const GclHeader *h = (const GclHeader *)c->file;
    if (c->file_size < sizeof *h || memcmp(h->magic, "GCEL", 4) != 0)
        return fail(pack_name, "not a .gcl file");
    if (h->version != GCL_VERSION && h->version != GCL_OLDEST)
        return fail(pack_name, "unsupported .gcl version (build the pack again)");
    if (!table_in_file(c, h->models_offset, h->model_count, (u32)sizeof(GclModel)) ||
        !table_in_file(c, h->refs_offset, h->ref_count, (u32)sizeof(GclRef)) ||
        !table_in_file(c, h->lights_offset, h->light_count, (u32)sizeof(GclLight)) ||
        !table_in_file(c, h->ids_offset, h->ref_count, (u32)sizeof(GclRefId)) ||
        ((h->refs_offset | h->lights_offset | h->ids_offset) & 3))
        return fail(pack_name, "damaged (a table is outside the file)");
    c->header = h;
    c->model_table = (const GclModel *)(c->file + h->models_offset);
    c->refs = (const GclRef *)(c->file + h->refs_offset);
    c->file_refs = c->refs;
    c->ref_ids = (const GclRefId *)(c->file + h->ids_offset);
    c->ref_count = h->ref_count;
    c->model_count = (int)h->model_count;
    c->lights = (const GclLight *)(c->file + h->lights_offset);
    c->light_count = h->light_count;
    c->light_objs = arena_alloc(arena, sizeof(GXLightObj) * (c->light_count + 1), 32);
    c->model_ids = arena_alloc(arena, sizeof(AssetId) * (size_t)(c->model_count + 1), 4);
    c->ref_hidden = arena_alloc(arena, c->ref_count + 1, 4);
    if (!c->light_objs || !c->model_ids || !c->ref_hidden) {
        c->header = NULL;
        return fail(pack_name, "no room in the arena for its tables");
    }
    for (u32 i = 0; i < c->light_count; i++) {
        if (c->lights[i].slot >= POINT_SLOTS) {
            c->header = NULL;
            return fail(pack_name, "damaged (a light has no valid slot)");
        }
    }
    if (h->doors_offset) {
        u32 count = 0;
        if (in_file(c, h->doors_offset, 8) && !(h->doors_offset & 3))
            count = *(const u32 *)(c->file + h->doors_offset);
        if (!count || count >= 0xFFFF || count > c->file_size / (u32)sizeof(GclDoor) ||
            !in_file(c, h->doors_offset + 8, count * (u32)sizeof(GclDoor))) {
            c->header = NULL;
            return fail(pack_name, "damaged (the doors' table is outside the file)");
        }
        c->ref_door = arena_alloc(arena, sizeof(u16) * (c->ref_count + 1), 4);
        if (!c->ref_door) {
            c->header = NULL;
            return fail(pack_name, "no room in the arena for its tables");
        }
        memset(c->ref_door, 0, sizeof(u16) * c->ref_count);
        c->doors = (const GclDoor *)(c->file + h->doors_offset + 8);
        c->door_count = count;
        for (u32 i = 0; i < count; i++) {
            const GclDoor *d = &c->doors[i];
            if (d->ref >= c->ref_count || !cell_string(c, d->interior) ||
                !cell_string(c, d->name) || !cell_string(c, d->label)) {
                c->header = NULL;
                return fail(pack_name, "damaged (a door's entry)");
            }
            c->ref_door[d->ref] = (u16)(i + 1);
        }
    }

    if (h->scripts_offset) {
        u32 count = 0;
        if (in_file(c, h->scripts_offset, 8) && !(h->scripts_offset & 3))
            count = *(const u32 *)(c->file + h->scripts_offset);
        if (!count || count > c->file_size / (u32)sizeof(GclScripted) ||
            !in_file(c, h->scripts_offset + 8, count * (u32)sizeof(GclScripted))) {
            c->header = NULL;
            return fail(pack_name, "damaged (the scripted objects' table is outside the file)");
        }
        c->scripted = (const GclScripted *)(c->file + h->scripts_offset + 8);
        c->scripted_count = count;
        for (u32 i = 0; i < count; i++) {
            const GclScripted *s = &c->scripted[i];
            if ((s->ref != GCL_NO_REF && s->ref >= c->ref_count) || !cell_string(c, s->object) ||
                !cell_string(c, s->script)) {
                c->header = NULL;
                return fail(pack_name, "damaged (a scripted object's entry)");
            }
        }
    }

    if (h->actors_offset) {
        u32 count = 0;
        if (in_file(c, h->actors_offset, 8) && !(h->actors_offset & 3))
            count = *(const u32 *)(c->file + h->actors_offset);
        if (!count || count > c->ref_count ||
            !in_file(c, h->actors_offset + 8, count * (u32)sizeof(GclActor))) {
            c->header = NULL;
            return fail(pack_name, "damaged (the creatures' table is outside the file)");
        }
        c->actors = (const GclActor *)(c->file + h->actors_offset + 8);
        c->actor_settled = arena_alloc(arena, count, 4);
        c->ref_actor = arena_alloc(arena, sizeof(u16) * c->ref_count, 4);
        if (!c->actor_settled || !c->ref_actor) {
            c->header = NULL;
            return fail(pack_name, "no room in the arena for its tables");
        }
        memset(c->actor_settled, 0, count);
        memset(c->ref_actor, 0, sizeof(u16) * c->ref_count);
        c->actor_count = count;
        for (u32 i = 0; i < count; i++) {
            if (!actor_valid(c, &c->actors[i])) {
                c->header = NULL;
                return fail(pack_name, "damaged (a creature's entry)");
            }
            c->ref_actor[c->actors[i].ref] = (u16)(i + 1);
        }
        const u32 names = *(const u32 *)(c->file + h->actors_offset + 4);
        if (names) {
            bool ok = !(names & 3) && in_file(c, names, count * (u32)sizeof(u32));
            c->actor_names = ok ? (const u32 *)(c->file + names) : NULL;
            for (u32 i = 0; ok && i < count; i++)
                ok = cell_string(c, c->actor_names[i]);
            if (!ok) {
                c->header = NULL;
                return fail(pack_name, "damaged (a creature's name)");
            }
        }
    }
    if (!celltree_open(c)) {
        c->header = NULL;
        return fail(pack_name, "damaged (the tree of its solid objects)");
    }
    if (h->grid_offset) {
        /* An exterior's is in its own coordinates, from its corner. */
        int x = 0, y = 0;
        if (!(h->flags & GCL_FLAG_INTERIOR))
            exterior_of(pack_name, &x, &y);
        c->has_grid =
            h->grid_offset < c->file_size &&
            pathgrid_open(&c->grid, c->file + h->grid_offset, (u32)c->file_size - h->grid_offset,
                          x * CELL_UNITS, y * CELL_UNITS);
        if (!c->has_grid)
            log_warn("cell", "%s: its path grid is damaged, or has more than %d points", pack_name,
                     PATHGRID_MAX_POINTS);
    }
    c->has_water = (h->flags & GCL_FLAG_WATER) != 0;
    c->water = h->water;

    if (h->names_offset) {
        if ((h->names_offset & 3) ||
            !table_in_file(c, h->names_offset, c->ref_count, (u32)sizeof(GclRefName))) {
            c->header = NULL;
            return fail(pack_name, "damaged (the placed objects' names are outside the file)");
        }
        c->ref_names = (const GclRefName *)(c->file + h->names_offset);
        for (u32 i = 0; i < c->ref_count; i++) {
            if (!cell_string(c, c->ref_names[i].name)) {
                c->header = NULL;
                return fail(pack_name, "damaged (a placed object's name)");
            }
        }
    }

    /* Its name for scripts: an interior's or a named exterior's own, else
     * its region's, else sDefaultCellname (the converter's choice, as
     * OpenMW's World::getCellName). Packs from before have none. */
    c->display_name = h->display_name_offset ? cell_string(c, h->display_name_offset) : NULL;
    if (!c->display_name)
        c->display_name = "";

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
    memset(c->ref_hidden, 0, c->ref_count);
    for (u32 r = 0; r < c->ref_count; r++)
        if (c->refs[r].radius > c->max_radius)
            c->max_radius = c->refs[r].radius;
    c->checksum = checksum_add(CHECKSUM_START, c->file, c->file_size);
    return true;
}

int cell_actor(const Cell *c, u32 ref)
{
    return c->ref_actor && ref < c->ref_count ? (int)c->ref_actor[ref] - 1 : -1;
}

const char *cell_actor_name(const Cell *c, int actor)
{
    const bool named = c->actor_names && actor >= 0 && (u32)actor < c->actor_count;
    return named ? cell_string(c, c->actor_names[actor]) : "";
}

int cell_ref_model(const Cell *c, u32 ref)
{
    for (int i = 0; i < c->model_count; i++) {
        const GclModel *m = &c->model_table[i];
        if (ref >= m->first_ref && ref - m->first_ref < m->ref_count)
            return i;
    }
    return -1;
}

const char *cell_string(const Cell *c, u32 offset)
{
    if (offset >= c->file_size || !memchr(c->file + offset, '\0', c->file_size - offset))
        return NULL;
    return (const char *)c->file + offset;
}

const GclDoor *cell_door(const Cell *c, u32 ref)
{
    if (!c->ref_door || ref >= c->ref_count || !c->ref_door[ref])
        return NULL;
    return &c->doors[c->ref_door[ref] - 1];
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
        if (!model)
            continue;
        /* Only what's drawn: objects scripts disabled (a quest's later
         * stages, like Raven Rock's) don't count. */
        const GclModel *m = &c->model_table[i];
        u32 shown = 0;
        for (u32 r = m->first_ref; r < m->first_ref + m->ref_count; r++)
            shown += !c->ref_hidden[r];
        total += model_triangle_count(model) * shown;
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

/* The blended pass: every shown cell's blended objects in view, drawn after
 * all the solid ones and farthest first, so nearer ones blend over farther
 * ones (as OpenMW sorts them). Within one object, its batches keep their
 * order. In .bss: 16 bytes each, 32 KB. */
#define MAX_BLENDED 2048

typedef struct Blended {
    f32 depth;
    const Cell *cell;
    u16 model;
    u8 planes;
    u8 reserved;
    u32 ref;
} Blended;

static Blended s_blended[MAX_BLENDED];
static int s_blended_count;
static int s_blended_dropped; /* past MAX_BLENDED this frame: not drawn */

static void queue_blended(const Cell *c, int model, u32 ref, f32 depth, u32 planes);

void cell_begin_frame(void)
{
    memset(s_slot_holds, 0, sizeof s_slot_holds);
    s_blended_count = 0;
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

/* What a sphere in view space (x, y, depth) crosses of what the GPU clips
 * against, as CLIP_ bits (0: wholly inside, nothing to clip). kx and ky:
 * sqrt(1 + tan^2) for each side (a sphere's distance past a side). */
static u32 clip_planes(const Frustum *f, f32 kx, f32 ky, f32 x, f32 y, f32 depth, f32 radius)
{
    u32 planes = 0;
    if (depth - radius <= f->near)
        planes |= CLIP_NEAR;
    if (depth + radius >= f->clip_far)
        planes |= CLIP_FAR;
    if (fabsf(x) + radius * kx >= depth * f->tan_half_x ||
        fabsf(y) + radius * ky >= depth * f->tan_half_y)
        planes |= CLIP_SIDES;
    return planes;
}

u32 frustum_clip_planes(const Frustum *f, Mtx view, const f32 p[3], f32 radius)
{
    f32 x = view[0][0] * p[0] + view[0][1] * p[1] + view[0][2] * p[2] + view[0][3];
    f32 y = view[1][0] * p[0] + view[1][1] * p[1] + view[1][2] * p[2] + view[1][3];
    f32 depth = -(view[2][0] * p[0] + view[2][1] * p[1] + view[2][2] * p[2] + view[2][3]);
    f32 kx = sqrtf(1.0f + f->tan_half_x * f->tan_half_x);
    f32 ky = sqrtf(1.0f + f->tan_half_y * f->tan_half_y);
    return clip_planes(f, kx, ky, x, y, depth, radius);
}

void cell_count_clipped(CellDrawStats *stats, u32 planes, u32 triangles)
{
    if (planes)
        stats->clipped_triangles += triangles;
    if (planes & CLIP_NEAR)
        stats->near_triangles += triangles;
    if (planes & CLIP_FAR)
        stats->far_triangles += triangles;
}

/* Roughly how much a light adds at an object (as the converter's
 * _strength() in cells.py): its brightness over its attenuation at the
 * sphere's nearest point. */
static f32 light_strength(const GclLight *l, const GclRef *ref)
{
    f32 dx = l->position[0] - ref->center[0];
    f32 dy = l->position[1] - ref->center[1];
    f32 dz = l->position[2] - ref->center[2];
    f32 d = sqrtf(dx * dx + dy * dy + dz * dz) - ref->radius;
    if (d < 0.0f)
        d = 0.0f;
    f32 falloff = l->attenuation[0] + l->attenuation[1] * d + l->attenuation[2] * d * d;
    f32 brightness = 0.2126f * l->color[0] + 0.7152f * l->color[1] + 0.0722f * l->color[2];
    return falloff <= 1.0f ? brightness : brightness / falloff;
}

/* Whose lights are on its objects: another cell's, for a stray's. */
static const Cell *lights_of(const Cell *c)
{
    return c->lit_by ? c->lit_by : c;
}

void cell_light(const Cell *own, GclRef *ref)
{
    const Cell *c = lights_of(own);
    f32 best[POINT_SLOTS] = { 0.0f };
    for (int s = 0; s < POINT_SLOTS; s++)
        ref->lights[s] = NO_LIGHT;
    for (u32 i = 0; i < c->light_count; i++) {
        const GclLight *l = &c->lights[i];
        f32 dx = l->position[0] - ref->center[0], dy = l->position[1] - ref->center[1],
            dz = l->position[2] - ref->center[2], reach = l->reach + ref->radius;
        if (dx * dx + dy * dy + dz * dz >= reach * reach)
            continue;
        f32 strength = light_strength(l, ref);
        if (ref->lights[l->slot] != NO_LIGHT && strength <= best[l->slot])
            continue;
        ref->lights[l->slot] = (u16)i;
        best[l->slot] = strength;
    }
}

/* The slots of an object's lights to use: all of them, or with more than
 * max, the strongest max. Returns how many. */
static int pick_lights(const Cell *c, const GclRef *ref, int max, int slots[POINT_SLOTS])
{
    int count = 0;
    f32 strength[POINT_SLOTS];
    for (int s = 0; s < POINT_SLOTS; s++)
        if (ref->lights[s] < c->light_count)
            slots[count++] = s;
    if (count <= max)
        return count;
    for (int i = 0; i < count; i++)
        strength[i] = light_strength(&c->lights[ref->lights[slots[i]]], ref);
    for (int i = 0; i < max; i++) { /* the strongest to the front */
        int best = i;
        for (int j = i + 1; j < count; j++)
            if (strength[j] > strength[best])
                best = j;
        f32 st = strength[i];
        int sl = slots[i];
        strength[i] = strength[best];
        slots[i] = slots[best];
        strength[best] = st;
        slots[best] = sl;
    }
    return max;
}

/* Loads an object's lights into their GX slots (only those a slot doesn't
 * hold already) and turns them on. Returns how many. */
static int use_lights(const Cell *own, const GclRef *ref, int max_lights, CellDrawStats *stats)
{
    const Cell *c = lights_of(own);
    u8 mask = 0;
    int slots[POINT_SLOTS];
    int lights = max_lights > 0 ? pick_lights(c, ref, max_lights, slots) : 0;
    for (int k = 0; k < lights; k++) {
        int s = slots[k];
        u16 light = ref->lights[s];
        if (s_slot_holds[s].cell != c || s_slot_holds[s].light != light) {
            GX_LoadLightObj(&c->light_objs[light], (u8)(GX_LIGHT0 << s));
            s_slot_holds[s].cell = c;
            s_slot_holds[s].light = light;
            stats->light_loads++;
        }
        mask |= (u8)(GX_LIGHT0 << s);
    }
    model_set_point_lights(mask);
    return lights;
}

/* Where a placed object is in view space, and whether it's in view. */
typedef struct InView {
    f32 x, y, depth;
    u32 planes; /* CLIP_ bits */
} InView;

static bool in_view(const Frustum *f, f32 kx, f32 ky, Mtx view, const GclRef *ref, bool culling,
                    InView *out)
{
    const f32 *p = ref->center;
    out->x = view[0][0] * p[0] + view[0][1] * p[1] + view[0][2] * p[2] + view[0][3];
    out->y = view[1][0] * p[0] + view[1][1] * p[1] + view[1][2] * p[2] + view[1][3];
    out->depth = -(view[2][0] * p[0] + view[2][1] * p[1] + view[2][2] * p[2] + view[2][3]);
    f32 r = ref->radius;
    if (culling && (out->depth + r < f->near || out->depth - r > f->far ||
                    fabsf(out->x) > out->depth * f->tan_half_x + r * kx ||
                    fabsf(out->y) > out->depth * f->tan_half_y + r * ky))
        return false;
    out->planes = clip_planes(f, kx, ky, out->x, out->y, out->depth, r);
    return true;
}

/* An actor's own pose (scene/actors.h); NULL for anything else. */
static const SkinMtx *pose_of(const Cell *c, u32 r)
{
    return c->ref_actor && c->ref_actor[r] ? actors_pose_of(c, r) : NULL;
}

void cell_draw(const Cell *c, Mtx view, const Frustum *f, CellDrawStats *stats)
{
    bool wireframe = model_wireframe_wanted();
    int max_lights = model_point_lights_max();
    bool culling = model_culling_wanted();
    if (!c->header)
        return;
    prepare_lights(c, view);
    /* A sphere is outside a side plane (through the eye) when its center is
     * more than its radius past it: |x| > depth x tan + radius x sqrt(1 + tan^2). */
    f32 kx = sqrtf(1.0f + f->tan_half_x * f->tan_half_x);
    f32 ky = sqrtf(1.0f + f->tan_half_y * f->tan_half_y);

    for (int i = 0; i < c->model_count; i++) {
        const Model *model = assets_model(c->model_ids[i]);
        if (!model)
            continue;
        u8 *lines = NULL; /* wireframe: made when a copy is first in view */
        u32 lines_size = 0;
        bool solid = model_has_pass(model, MODEL_PASS_SOLID);
        bool blended = model_has_pass(model, MODEL_PASS_BLENDED);
        u32 triangles = model_triangle_count(model);
        const GclModel *m = &c->model_table[i];
        for (u32 r = m->first_ref; r < m->first_ref + m->ref_count; r++) {
            const GclRef *ref = &c->refs[r];
            if (c->ref_hidden[r])
                continue; /* disabled or deleted (world/worldstate.h) */
            InView v;
            if (!in_view(f, kx, ky, view, ref, culling, &v)) {
                stats->culled++;
                continue;
            }
            /* Wholly inside the view: nothing for the GPU to clip. */
            model_set_clipping(v.planes != 0);
            if (wireframe) {
                if (!lines &&
                    !wireframe_lines(model, assets_key(c->model_ids[i]), &lines, &lines_size))
                    break; /* no room this frame */
                model_draw_wireframe(model, lines, lines_size, view, (f32(*)[4])ref->matrix);
                stats->drawn++;
                stats->triangles += triangles;
                continue;
            }
            int lights = 0;
            if (solid) {
                lights = use_lights(c, ref, max_lights, stats);
                model_draw_posed(model, view, (f32(*)[4])ref->matrix, MODEL_PASS_SOLID,
                                 pose_of(c, r));
            }
            stats->drawn++;
            stats->triangles += triangles;
            cell_count_clipped(stats, v.planes, triangles);
            stats->lit_triangles += triangles * (u32)lights;
            if (blended)
                queue_blended(c, i, r, v.depth, v.planes);
        }
    }
}

static void queue_blended(const Cell *c, int model, u32 ref, f32 depth, u32 planes)
{
    if (s_blended_count == MAX_BLENDED) {
        s_blended_dropped++;
        return;
    }
    Blended *b = &s_blended[s_blended_count++];
    b->depth = depth;
    b->cell = c;
    b->model = (u16)model;
    b->planes = (u8)planes;
    b->ref = ref;
}

static int farther_first(const void *a, const void *b)
{
    f32 da = ((const Blended *)a)->depth, db = ((const Blended *)b)->depth;
    return da < db ? 1 : da > db ? -1 : 0;
}

void cell_draw_blended(Mtx view, CellDrawStats *stats)
{
    if (s_blended_dropped) {
        log_warn("cell", "%d blended objects past the %d sorted; not drawn", s_blended_dropped,
                 MAX_BLENDED);
        s_blended_dropped = 0;
    }
    qsort(s_blended, (size_t)s_blended_count, sizeof s_blended[0], farther_first);
    int max_lights = model_point_lights_max();
    for (int k = 0; k < s_blended_count; k++) {
        const Blended *b = &s_blended[k];
        const Cell *c = b->cell;
        const Model *model = assets_model(c->model_ids[b->model]);
        if (!model)
            continue;
        const GclRef *ref = &c->refs[b->ref];
        model_set_clipping(b->planes != 0);
        use_lights(c, ref, max_lights, stats);
        model_draw_posed(model, view, (f32(*)[4])ref->matrix, MODEL_PASS_BLENDED,
                         pose_of(c, b->ref));
    }
    s_blended_count = 0;
}

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/checksum.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "core/settings.h"
#include "gfx/texture.h"
#include "gfx/video.h"
#include "scene/model.h"

/* Models use vertex format 2; draw2d uses 0 and 1. The converter writes
 * this number into every display list command. */
#define MODEL_VTXFMT GX_VTXFMT2

#define ATTR_NORMAL 0x01
#define ATTR_COLOR  0x02
#define ATTR_UV     0x04

#define VERTEX_COLOR_EMISSIVE        1
#define VERTEX_COLOR_AMBIENT_DIFFUSE 2

#define ALPHA_BLEND 0x0001
#define ALPHA_TEST  0x0200

#define RENDER_TWO_SIDED      0x01
#define RENDER_NO_DEPTH_TEST  0x02
#define RENDER_NO_DEPTH_WRITE 0x04

#define NO_TEXTURE 0xFFFF
#define GX_NOP     0x00 /* display list padding (libogc doesn't name it) */

/* Default lighting: a fixed sun from above and the front right, plus grey
 * ambient. Cells set their own (model_set_lighting). */
static const GXColor k_default_light = { 190, 190, 190, 255 };
static const GXColor k_default_ambient = { 96, 96, 96, 255 };
static const guVector k_default_toward_light = { 0.4f, -0.6f, 0.7f };

static GXColor s_light = k_default_light;
static u8 s_point_lights; /* GX_LIGHT0-6 mask; GX_LIGHT7 is the sun */

static bool s_fog_wanted;
static f32 s_fog_start, s_fog_end, s_fog_near, s_fog_far;
static GXColor s_fog_color;
static GXFogAdjTbl s_fog_table;

/* Debug render toggles (settings). */
static bool s_textures = true;
static bool s_lighting = true;
static bool s_fog = true;
static bool s_wireframe = false;
static GXColor s_ambient = k_default_ambient;
static guVector s_toward_light = k_default_toward_light;

/* The file layout, big-endian like the Wii, so these overlay the file. */
struct GmdHeader {
    char magic[4];
    u16 version;
    u16 batch_count;
    u16 texture_count;
    u8 uv_frac;
    u8 reserved;
    f32 scale;
    f32 center[3];
    f32 radius;
    u32 positions_offset, positions_count;
    u32 normals_offset, normals_count;
    u32 colors_offset, colors_count;
    u32 uvs_offset, uvs_count;
};

struct GmdBatch {
    u32 list_offset;
    u32 list_size;
    u16 texture;
    u16 triangles;
    u8 attributes;
    u8 vertex_colors;
    u16 alpha_flags;
    u8 alpha_threshold;
    u8 render_flags;
    u8 wrap;
    u8 diffuse[4];
    u8 ambient[3];
    u8 emissive[3];
    u8 reserved[3];
};

struct TextureCacheEntry {
    const u8 *name; /* length byte, then the name, inside a model file */
    GXTexObj obj;
    u32 position; /* in the pack: textures load in this order */
    u8 done;      /* loading was tried; loaded says whether it worked */
    u8 loaded;
    u8 invalid; /* the file is there, but isn't a usable .gtx */
    u8 repeats;
    u8 warned; /* a missing texture is logged once */
};

_Static_assert(sizeof(struct GmdHeader) == 64, "the .gmd header is 64 bytes");
_Static_assert(sizeof(struct GmdBatch) == 32, "a .gmd batch entry is 32 bytes");

static u32 s_draw_calls;

static bool fail(const char *relative, const char *why)
{
    log_warn("model", "%s: %s", relative, why);
    return false;
}

static bool in_file(const Model *m, u32 offset, u32 size)
{
    return offset <= m->file_size && size <= m->file_size - offset;
}

bool texture_cache_init(TextureCache *cache, Arena *arena, int capacity)
{
    cache->count = 0;
    cache->loaded_count = 0;
    cache->entries = arena_alloc(arena, sizeof(TextureCacheEntry) * (size_t)capacity, 32);
    cache->capacity = cache->entries ? capacity : 0;
    return cache->entries != NULL;
}

static TextureCacheEntry *cache_find(TextureCache *cache, const u8 *name)
{
    for (int i = 0; cache && i < cache->count; i++) {
        const u8 *other = cache->entries[i].name;
        if (other[0] == name[0] && memcmp(other + 1, name + 1, name[0]) == 0)
            return &cache->entries[i];
    }
    return NULL;
}

/* A length-prefixed name as a C string. */
static void name_to_path(const u8 *name, char *path)
{
    memcpy(path, name + 1, name[0]);
    path[name[0]] = '\0';
}

static void read_texture(TextureCacheEntry *e, Arena *arena)
{
    char path[256];
    name_to_path(e->name, path);
    size_t size = 0;
    void *data = e->name[0] ? gamedata_load(path, arena, &size) : NULL;
    bool repeats = false;
    e->loaded = data && texture_init_gtx(&e->obj, data, size, &repeats);
    e->invalid = data && !e->loaded;
    e->repeats = repeats;
    e->done = true;
}

void texture_cache_want(TextureCache *cache, const u8 *name)
{
    if (!cache || cache->count >= cache->capacity || cache_find(cache, name))
        return;
    char path[256];
    name_to_path(name, path);
    TextureCacheEntry *e = &cache->entries[cache->count++];
    memset(e, 0, sizeof *e);
    e->name = name;
    e->position = gamedata_position(path);
}

static int by_position(const void *a, const void *b)
{
    u32 pa = ((const TextureCacheEntry *)a)->position;
    u32 pb = ((const TextureCacheEntry *)b)->position;
    return (pa > pb) - (pa < pb);
}

void texture_cache_load(TextureCache *cache, Arena *arena)
{
    if (!cache)
        return;
    /* Nothing points at entries yet (models find theirs by name), so the
     * new ones can be sorted where they are. */
    TextureCacheEntry *first = cache->entries + cache->loaded_count;
    size_t count = (size_t)(cache->count - cache->loaded_count);
    qsort(first, count, sizeof *first, by_position);
    for (size_t i = 0; i < count; i++)
        if (!first[i].done) /* model_load_texture() may have read it already */
            read_texture(&first[i], arena);
    cache->loaded_count = cache->count;
}

bool model_load_texture(TextureCache *cache, const u8 *name, Arena *arena, GXTexObj *obj,
                        bool *repeats, const char *user)
{
    /* Shared with another model: the texture object is copied, since
     * drawing changes its wrap mode. */
    TextureCacheEntry local, *e = cache_find(cache, name);
    if (!e && cache && cache->count < cache->capacity) {
        texture_cache_want(cache, name);
        e = cache_find(cache, name);
    }
    if (!e) {
        memset(&local, 0, sizeof local);
        local.name = name;
        e = &local;
    }
    if (!e->done)
        read_texture(e, arena);
    if (!e->loaded && !e->warned) {
        char path[256];
        name_to_path(name, path);
        log_warn("model", "%s: texture %s %s", user, name[0] ? path : "(none)",
                 e->invalid ? "isn't a valid .gtx file" : "is missing");
        e->warned = true;
    }
    *obj = e->obj;
    *repeats = e->repeats;
    return e->loaded;
}

bool model_load(Model *m, const char *relative, Arena *arena, TextureCache *cache)
{
    if (!model_load_file(m, relative, arena))
        return false;
    model_take_textures(m, cache, arena, relative);
    return true;
}

bool model_load_file(Model *m, const char *relative, Arena *arena)
{
    memset(m, 0, sizeof *m);
    m->file = gamedata_load(relative, arena, &m->file_size);
    if (!m->file)
        return fail(relative, "can't read it (missing, or too big for the arena)");

    const GmdHeader *h = (const GmdHeader *)m->file;
    if (m->file_size < sizeof *h || memcmp(h->magic, "GMDL", 4) != 0)
        return fail(relative, "not a .gmd file");
    if (h->version != 1)
        return fail(relative, "unsupported .gmd version (convert it again)");
    m->header = h;
    m->batches = (const GmdBatch *)(m->file + sizeof *h);
    if (!in_file(m, sizeof *h, h->batch_count * (u32)sizeof(GmdBatch)) ||
        !in_file(m, h->positions_offset, h->positions_count * 6) ||
        !in_file(m, h->normals_offset, h->normals_count * 3) ||
        !in_file(m, h->colors_offset, h->colors_count * 4) ||
        !in_file(m, h->uvs_offset, h->uvs_count * 4))
        return fail(relative, "damaged (an array is outside the file)");
    for (int i = 0; i < h->batch_count; i++) {
        const GmdBatch *b = &m->batches[i];
        if (!in_file(m, b->list_offset, b->list_size) || (b->list_offset | b->list_size) & 31)
            return fail(relative, "damaged (a display list is outside the file)");
        if (b->texture != NO_TEXTURE && b->texture >= h->texture_count)
            return fail(relative, "damaged (a batch uses a texture that isn't listed)");
        if (((b->attributes & ATTR_NORMAL) && !h->normals_count) ||
            ((b->attributes & ATTR_COLOR) && !h->colors_count) ||
            ((b->attributes & ATTR_UV) && !h->uvs_count))
            return fail(relative, "damaged (a batch uses an array the file doesn't have)");
    }

    /* Texture names follow the batch table: a length byte, then the name. */
    int count = h->texture_count;
    m->textures = arena_alloc(arena, sizeof(GXTexObj) * (count ? count : 1), 32);
    m->texture_loaded = arena_alloc(arena, count ? count : 1, 1);
    m->texture_repeats = arena_alloc(arena, count ? count : 1, 1);
    if (!m->textures || !m->texture_loaded || !m->texture_repeats)
        return fail(relative, "no room in the arena for its textures");
    u32 pos = sizeof *h + h->batch_count * (u32)sizeof(GmdBatch);
    pos = (pos + 31) & ~31u;
    m->names_offset = pos;
    for (int i = 0; i < count; i++) {
        if (pos >= m->file_size || !in_file(m, pos + 1, m->file[pos]))
            return fail(relative, "damaged (texture names run past the end)");
        pos += 1 + m->file[pos];
    }
    memset(m->texture_loaded, 0, count ? count : 1);

    m->checksum = checksum_add(CHECKSUM_START, m->file, m->file_size);
    /* New data may sit where an old model's was: drop stale GPU caches. */
    GX_InvVtxCache();
    return true;
}

void model_want_textures(const Model *m, TextureCache *cache)
{
    u32 pos = m->names_offset;
    for (int i = 0; i < m->header->texture_count; i++) {
        texture_cache_want(cache, m->file + pos);
        pos += 1 + m->file[pos];
    }
}

void model_take_textures(Model *m, TextureCache *cache, Arena *arena, const char *user)
{
    u32 pos = m->names_offset;
    m->missing_textures = 0;
    for (int i = 0; i < m->header->texture_count; i++) {
        bool repeats = false;
        m->texture_loaded[i] =
            model_load_texture(cache, m->file + pos, arena, &m->textures[i], &repeats, user);
        m->texture_repeats[i] = repeats;
        m->missing_textures += !m->texture_loaded[i];
        pos += 1 + m->file[pos];
    }
    GX_InvalidateTexAll();
}

bool model_intact(const Model *m)
{
    return !m->header || checksum_add(CHECKSUM_START, m->file, m->file_size) == m->checksum;
}

int model_batch_count(const Model *m)
{
    return m->header ? m->header->batch_count : 0;
}

int model_texture_count(const Model *m)
{
    return m->header ? m->header->texture_count : 0;
}

u32 model_triangle_count(const Model *m)
{
    u32 total = 0;
    for (int i = 0; i < model_batch_count(m); i++)
        total += m->batches[i].triangles;
    return total;
}

void model_bounds(const Model *m, guVector *center, f32 *radius)
{
    const GmdHeader *h = m->header;
    center->x = h->center[0];
    center->y = h->center[1];
    center->z = h->center[2];
    *radius = h->radius > 0.0f ? h->radius : 1.0f;
}

void model_init(void)
{
    settings_add_bool("render.textures", &s_textures, "draw textures (off: colors and light only)");
    settings_add_bool("render.lighting", &s_lighting, "light models (off: full brightness)");
    settings_add_bool("render.fog", &s_fog, "draw fog");
    settings_add_bool("render.wireframe", &s_wireframe, "draw triangle edges as lines (cells)");
}

void model_set_fog(f32 start, f32 end, f32 near, f32 far, GXColor color)
{
    s_fog_wanted = true;
    s_fog_start = start;
    s_fog_end = end > start ? end : start + 1.0f;
    s_fog_near = near;
    s_fog_far = far;
    s_fog_color = color;
}

void model_clear_fog(void)
{
    s_fog_wanted = false;
}

void model_set_lighting(GXColor ambient, GXColor light, guVector toward_light)
{
    s_ambient = ambient;
    s_light = light;
    s_toward_light = toward_light;
}

void model_reset_lighting(void)
{
    model_set_lighting(k_default_ambient, k_default_light, k_default_toward_light);
}

GXColor model_ambient(void)
{
    return s_ambient;
}

void model_set_point_lights(u8 mask)
{
    s_point_lights = mask & (u8)~GX_LIGHT7;
}

void model_begin(Mtx44 projection, Mtx view)
{
    GX_LoadProjectionMtx(projection, GX_PERSPECTIVE);
    GX_SetCurrentMtx(GX_PNMTX0);

    GX_SetVtxAttrFmt(MODEL_VTXFMT, GX_VA_POS, GX_POS_XYZ, GX_S16, 0);
    GX_SetVtxAttrFmt(MODEL_VTXFMT, GX_VA_NRM, GX_NRM_XYZ, GX_S8, 6); /* GX fixes this frac */
    GX_SetVtxAttrFmt(MODEL_VTXFMT, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);

    /* The light is far away along a fixed direction, so it acts like the
     * sun. GX wants its position in view space. */
    guVector dir = s_toward_light, view_dir;
    guVecNormalize(&dir);
    guVecMultiplySR(view, &dir, &view_dir);
    GXLightObj light;
    GX_InitLightPos(&light, view_dir.x * 100000.0f, view_dir.y * 100000.0f, view_dir.z * 100000.0f);
    GX_InitLightDir(&light, 0.0f, 0.0f, -1.0f);
    GX_InitLightColor(&light, s_light);
    /* The channel uses spot attenuation for the point lights; all ones and
     * zeros here mean the sun doesn't fade. */
    GX_InitLightAttn(&light, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
    GX_LoadLightObj(&light, GX_LIGHT7);
    s_point_lights = 0;

    if (s_fog_wanted && s_fog) {
        u16 width = video_mode()->fbWidth;
        GX_SetFog(GX_FOG_PERSP_LIN, s_fog_start, s_fog_end, s_fog_near, s_fog_far, s_fog_color);
        GX_InitFogAdjTable(&s_fog_table, width, projection);
        GX_SetFogRangeAdj(GX_ENABLE, width / 2, &s_fog_table);
    }

    GX_SetNumChans(1);
    GX_SetNumTevStages(1);
}

/* NiAlphaProperty test functions run ALWAYS, LESS, ..., NEVER; GX's run
 * NEVER, LESS, ..., ALWAYS. The ones in between match. */
static u8 gx_compare(u32 nif_function)
{
    switch (nif_function) {
    case 0: return GX_ALWAYS;
    case 7: return GX_NEVER;
    default: return (u8)nif_function;
    }
}

/* NiAlphaProperty blend factors (OpenGL's) to GX. GX can't read the source
 * color as a source factor or the destination color as a destination
 * factor, and the framebuffer has no alpha. */
static u8 gx_blend_factor(u32 nif_factor, bool source)
{
    switch (nif_factor) {
    case 0: return GX_BL_ONE;
    case 1: return GX_BL_ZERO;
    case 2: return source ? GX_BL_ONE : GX_BL_SRCCLR;
    case 3: return source ? GX_BL_ZERO : GX_BL_INVSRCCLR;
    case 4: return source ? GX_BL_DSTCLR : GX_BL_ZERO;
    case 5: return source ? GX_BL_INVDSTCLR : GX_BL_ONE;
    case 6: return GX_BL_SRCALPHA;
    case 7: return GX_BL_INVSRCALPHA;
    case 8: return GX_BL_ONE;  /* destination alpha */
    case 9: return GX_BL_ZERO; /* 1 - destination alpha */
    default: return GX_BL_SRCALPHA;
    }
}

static u8 add_clamped(u32 a, u32 b)
{
    return (u8)(a + b > 255 ? 255 : a + b);
}

static void setup_batch(const Model *m, const GmdBatch *b)
{
    bool textured = s_textures && b->texture != NO_TEXTURE && m->texture_loaded[b->texture] &&
                    (b->attributes & ATTR_UV);
    bool vertex_color = (b->attributes & ATTR_COLOR) != 0;
    bool lit = s_lighting && (b->attributes & ATTR_NORMAL) != 0;
    u8 mat_src = vertex_color ? GX_SRC_VTX : GX_SRC_REG;

    /* Vertex descriptor: indexed attributes, in the converter's order. */
    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_INDEX16);
    if (b->attributes & ATTR_NORMAL)
        GX_SetVtxDesc(GX_VA_NRM, GX_INDEX16);
    if (b->attributes & ATTR_COLOR)
        GX_SetVtxDesc(GX_VA_CLR0, GX_INDEX16);
    if (b->attributes & ATTR_UV)
        GX_SetVtxDesc(GX_VA_TEX0, GX_INDEX16);

    /* Lighting: GX computes material x (ambient + lights). Emissive colors
     * don't depend on lights, so they join the ambient. Emissive vertex
     * colors are shown unlit. */
    bool emissive_vertex = vertex_color && b->vertex_colors == VERTEX_COLOR_EMISSIVE;
    GXColor ambient = { add_clamped(s_ambient.r, b->emissive[0]),
                        add_clamped(s_ambient.g, b->emissive[1]),
                        add_clamped(s_ambient.b, b->emissive[2]), 255 };
    GXColor material = { b->diffuse[0], b->diffuse[1], b->diffuse[2], b->diffuse[3] };
    GX_SetChanCtrl(GX_COLOR0, (lit && !emissive_vertex) ? GX_ENABLE : GX_DISABLE, GX_SRC_REG,
                   mat_src, GX_LIGHT7 | s_point_lights, GX_DF_CLAMP, GX_AF_SPOT);
    GX_SetChanCtrl(GX_ALPHA0, GX_DISABLE, GX_SRC_REG, mat_src, GX_LIGHTNULL, GX_DF_NONE,
                   GX_AF_NONE);
    GX_SetChanAmbColor(GX_COLOR0A0, ambient);
    GX_SetChanMatColor(GX_COLOR0A0, material);

    if (textured) {
        GXTexObj *tex = &m->textures[b->texture];
        if (m->texture_repeats[b->texture]) {
            /* NIF wrap modes: bit 1 repeats S, bit 0 repeats T. */
            GX_InitTexObjWrapMode(tex, (b->wrap & 2) ? GX_REPEAT : GX_CLAMP,
                                  (b->wrap & 1) ? GX_REPEAT : GX_CLAMP);
        }
        GX_LoadTexObj(tex, GX_TEXMAP0);
        GX_SetVtxAttrFmt(MODEL_VTXFMT, GX_VA_TEX0, GX_TEX_ST, GX_S16, m->header->uv_frac);
        GX_SetNumTexGens(1);
        GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
        GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
        GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    } else {
        if (b->attributes & ATTR_UV) /* texture missing: coordinates still in the stream */
            GX_SetVtxAttrFmt(MODEL_VTXFMT, GX_VA_TEX0, GX_TEX_ST, GX_S16, m->header->uv_frac);
        GX_SetNumTexGens(0);
        GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
        GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    }

    bool blend = (b->alpha_flags & ALPHA_BLEND) != 0;
    if (b->alpha_flags & ALPHA_TEST) {
        GX_SetAlphaCompare(gx_compare((b->alpha_flags >> 10) & 7), b->alpha_threshold, GX_AOP_AND,
                           GX_ALWAYS, 0);
        GX_SetZCompLoc(GX_FALSE); /* depth after the alpha test, or cut-outs block */
    } else {
        GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
        GX_SetZCompLoc(GX_TRUE);
    }
    if (blend)
        GX_SetBlendMode(GX_BM_BLEND, gx_blend_factor((b->alpha_flags >> 1) & 15, true),
                        gx_blend_factor((b->alpha_flags >> 5) & 15, false), GX_LO_CLEAR);
    else
        GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);

    /* Depth writes follow NiZBufferProperty, as in OpenMW, which sorts
     * blended objects back to front. Nothing is sorted yet, so purely
     * blended batches (no alpha test) don't write depth for now: otherwise
     * layered effects hide each other. Blended foliage has an alpha test
     * and writes depth. */
    bool depth_test = !(b->render_flags & RENDER_NO_DEPTH_TEST);
    bool depth_write =
        !(b->render_flags & RENDER_NO_DEPTH_WRITE) && !(blend && !(b->alpha_flags & ALPHA_TEST));
    GX_SetZMode(depth_test ? GX_TRUE : GX_FALSE, GX_LEQUAL, depth_write ? GX_TRUE : GX_FALSE);

    /* GX treats clockwise triangles as front-facing; Morrowind's front
     * faces are counterclockwise, so its back faces are GX's front. */
    GX_SetCullMode((b->render_flags & RENDER_TWO_SIDED) ? GX_CULL_NONE : GX_CULL_FRONT);
}

static bool in_pass(const GmdBatch *b, ModelPass pass)
{
    if (pass == MODEL_PASS_ALL)
        return true;
    bool late = (b->alpha_flags & ALPHA_BLEND) && !(b->alpha_flags & ALPHA_TEST);
    return late == (pass == MODEL_PASS_BLENDED);
}

bool model_has_pass(const Model *m, ModelPass pass)
{
    for (int i = 0; i < model_batch_count(m); i++)
        if (in_pass(&m->batches[i], pass))
            return true;
    return false;
}

void model_draw(const Model *m, Mtx view, Mtx world)
{
    model_draw_pass(m, view, world, MODEL_PASS_ALL);
}

/* Loads the position and normal matrices that place the model. */
static void load_matrices(const Model *m, Mtx view, Mtx world)
{
    const GmdHeader *h = m->header;
    /* Positions are stored as center + scale x (16-bit value). */
    Mtx local, placed, modelview;
    guMtxScale(local, h->scale, h->scale, h->scale);
    local[0][3] = h->center[0];
    local[1][3] = h->center[1];
    local[2][3] = h->center[2];
    if (world)
        guMtxConcat(world, local, placed);
    else
        guMtxCopy(local, placed);
    guMtxConcat(view, placed, modelview);
    GX_LoadPosMtxImm(modelview, GX_PNMTX0);

    /* Normals are stored unscaled, in model space, so they only turn: by
     * the world's rotation (its scale divided out, as GX doesn't
     * renormalize) and the view's. */
    if (world) {
        f32 scale = sqrtf(world[0][0] * world[0][0] + world[1][0] * world[1][0] +
                          world[2][0] * world[2][0]);
        f32 inv = scale > 1e-6f ? 1.0f / scale : 1.0f;
        Mtx rotation, normal;
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 3; c++)
                rotation[r][c] = world[r][c] * inv;
            rotation[r][3] = 0.0f;
        }
        guMtxConcat(view, rotation, normal);
        GX_LoadNrmMtxImm(normal, GX_PNMTX0);
    } else {
        GX_LoadNrmMtxImm(view, GX_PNMTX0);
    }
}

void model_draw_pass(const Model *m, Mtx view, Mtx world, ModelPass pass)
{
    const GmdHeader *h = m->header;
    if (!h || (pass != MODEL_PASS_ALL && !model_has_pass(m, pass)))
        return;
    load_matrices(m, view, world);

    GX_SetArray(GX_VA_POS, m->file + h->positions_offset, 6);
    if (h->normals_count)
        GX_SetArray(GX_VA_NRM, m->file + h->normals_offset, 3);
    if (h->colors_count)
        GX_SetArray(GX_VA_CLR0, m->file + h->colors_offset, 4);
    if (h->uvs_count)
        GX_SetArray(GX_VA_TEX0, m->file + h->uvs_offset, 4);

    for (int i = 0; i < h->batch_count; i++) {
        const GmdBatch *b = &m->batches[i];
        if (!in_pass(b, pass))
            continue;
        setup_batch(m, b);
        GX_CallDispList(m->file + b->list_offset, b->list_size);
        s_draw_calls++;
    }
}

bool model_wireframe_wanted(void)
{
    return s_wireframe;
}

bool model_textures_wanted(void)
{
    return s_textures;
}

bool model_lighting_wanted(void)
{
    return s_lighting;
}

/* The display lists' commands (formats.md): strips and triangle lists of
 * vertices, each a position index then the batch's other indices. Calls
 * edge(a, b) for every triangle edge, by position index. */
static void each_edge(const Model *m, void (*edge)(u16, u16, void *), void *ctx)
{
    for (int i = 0; i < m->header->batch_count; i++) {
        const GmdBatch *b = &m->batches[i];
        u32 stride = 2 * (1 + ((b->attributes & ATTR_NORMAL) != 0) +
                          ((b->attributes & ATTR_COLOR) != 0) + ((b->attributes & ATTR_UV) != 0));
        const u8 *p = m->file + b->list_offset, *end = p + b->list_size;
        while (p + 3 <= end) {
            u8 op = p[0];
            if (op == GX_NOP) {
                p++;
                continue;
            }
            u16 count = (u16)(p[1] << 8 | p[2]);
            const u8 *v = p + 3;
            p = v + count * stride;
            if (p > end)
                break;
#define POS(k) ((u16)(v[(k) * stride] << 8 | v[(k) * stride + 1]))
            if ((op & 0xF8) == GX_TRIANGLESTRIP) {
                for (u32 k = 0; k + 2 < count; k++) {
                    edge(POS(k), POS(k + 1), ctx);
                    edge(POS(k), POS(k + 2), ctx);
                }
                if (count >= 2)
                    edge(POS(count - 2), POS(count - 1), ctx);
            } else if ((op & 0xF8) == GX_TRIANGLES) {
                for (u32 k = 0; k + 2 < count; k += 3) {
                    edge(POS(k), POS(k + 1), ctx);
                    edge(POS(k + 1), POS(k + 2), ctx);
                    edge(POS(k + 2), POS(k), ctx);
                }
            }
#undef POS
        }
    }
}

typedef struct LineWriter {
    u8 *out;        /* NULL: just count */
    u32 size;       /* bytes written (or needed) */
    u32 in_command; /* vertices in the open GX_LINES command */
    u32 header;     /* where the open command's count goes */
} LineWriter;

#define MAX_LINE_VERTICES 65534 /* even, under the u16 count */

static void put_edge(u16 a, u16 b, void *ctx)
{
    LineWriter *w = ctx;
    if (w->in_command == 0 || w->in_command >= MAX_LINE_VERTICES) {
        if (w->out && w->in_command) {
            w->out[w->header + 1] = (u8)(w->in_command >> 8);
            w->out[w->header + 2] = (u8)w->in_command;
        }
        w->header = w->size;
        if (w->out)
            w->out[w->size] = GX_LINES | MODEL_VTXFMT;
        w->size += 3;
        w->in_command = 0;
    }
    if (w->out) {
        w->out[w->size] = (u8)(a >> 8);
        w->out[w->size + 1] = (u8)a;
        w->out[w->size + 2] = (u8)(b >> 8);
        w->out[w->size + 3] = (u8)b;
    }
    w->size += 4;
    w->in_command += 2;
}

bool model_build_wireframe(Model *m, Arena *arena)
{
    if (m->wireframe)
        return true;
    if (!m->header)
        return false;
    LineWriter count = { 0 };
    each_edge(m, put_edge, &count);
    if (count.size == 0)
        return false;
    u32 size = (count.size + 31) & ~31u;
    u8 *out = arena_alloc(arena, size, 32);
    if (!out)
        return false;
    LineWriter w = { .out = out };
    each_edge(m, put_edge, &w);
    out[w.header + 1] = (u8)(w.in_command >> 8);
    out[w.header + 2] = (u8)w.in_command;
    memset(out + w.size, GX_NOP, size - w.size);
    DCFlushRange(out, size);
    m->wireframe = out;
    m->wireframe_size = size;
    return true;
}

void model_draw_wireframe(const Model *m, Mtx view, Mtx world)
{
    if (!m->wireframe)
        return;
    load_matrices(m, view, world);
    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_INDEX16);
    GX_SetArray(GX_VA_POS, m->file + m->header->positions_offset, 6);
    GXColor white = { 0xe8, 0xe8, 0xe8, 0xff };
    GX_SetChanCtrl(GX_COLOR0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHTNULL, GX_DF_NONE,
                   GX_AF_NONE);
    GX_SetChanCtrl(GX_ALPHA0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHTNULL, GX_DF_NONE,
                   GX_AF_NONE);
    GX_SetChanMatColor(GX_COLOR0A0, white);
    GX_SetNumTexGens(0);
    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GX_SetZCompLoc(GX_TRUE);
    GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
    GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GX_SetCullMode(GX_CULL_NONE);
    GX_SetLineWidth(9, GX_TO_ZERO); /* 1.5 pixels: units of 1/6 */
    GX_CallDispList(m->wireframe, m->wireframe_size);
    s_draw_calls++;
}

void model_end(void)
{
    /* Back to what the 2D code assumes. */
    GX_SetFog(GX_FOG_NONE, 0.0f, 1.0f, 0.1f, 1.0f, s_fog_color);
    GX_SetFogRangeAdj(GX_DISABLE, 0, NULL);
    GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GX_SetZCompLoc(GX_TRUE);
    GX_SetCullMode(GX_CULL_NONE);
}

u32 model_take_draw_calls(void)
{
    u32 calls = s_draw_calls;
    s_draw_calls = 0;
    return calls;
}

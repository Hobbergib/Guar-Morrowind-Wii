#include <stdio.h>
#include <string.h>

#include "core/log.h"
#include "core/storage.h"
#include "gfx/texture.h"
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

/* Lighting for now: a fixed sun from above and the front right, plus
 * ambient. Real lighting comes with cells (Phase 3). */
static const GXColor k_light = { 190, 190, 190, 255 };
#define AMBIENT 96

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

bool model_load(Model *m, const char *relative, Arena *arena)
{
    memset(m, 0, sizeof *m);
    char path[256];
    snprintf(path, sizeof path, "data/%s", relative);
    m->file = storage_load(path, arena, &m->file_size);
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
    for (int i = 0; i < count; i++) {
        if (pos >= m->file_size || !in_file(m, pos + 1, m->file[pos]))
            return fail(relative, "damaged (texture names run past the end)");
        char name[256];
        u8 len = m->file[pos];
        memcpy(name, m->file + pos + 1, len);
        name[len] = '\0';
        pos += 1 + len;

        char tex_path[300];
        snprintf(tex_path, sizeof tex_path, "data/%s", name);
        size_t size = 0;
        void *data = storage_load(tex_path, arena, &size);
        bool repeats = false;
        m->texture_loaded[i] = data && texture_init_gtx(&m->textures[i], data, size, &repeats);
        m->texture_repeats[i] = repeats;
        if (!m->texture_loaded[i]) {
            m->missing_textures++;
            log_warn("model", "%s: texture %s %s", relative, name,
                     data ? "isn't a valid .gtx file" : "is missing");
        }
    }

    /* New data may sit where an old model's was: drop stale GPU caches. */
    GX_InvVtxCache();
    GX_InvalidateTexAll();
    return true;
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

void model_begin(Mtx44 projection, Mtx view)
{
    GX_LoadProjectionMtx(projection, GX_PERSPECTIVE);
    GX_SetCurrentMtx(GX_PNMTX0);

    GX_SetVtxAttrFmt(MODEL_VTXFMT, GX_VA_POS, GX_POS_XYZ, GX_S16, 0);
    GX_SetVtxAttrFmt(MODEL_VTXFMT, GX_VA_NRM, GX_NRM_XYZ, GX_S8, 6); /* GX fixes this frac */
    GX_SetVtxAttrFmt(MODEL_VTXFMT, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);

    /* The light is far away along a fixed direction, so it acts like the
     * sun. GX wants its position in view space. */
    guVector dir = { 0.4f, -0.6f, 0.7f }, view_dir;
    guVecNormalize(&dir);
    guVecMultiplySR(view, &dir, &view_dir);
    GXLightObj light;
    GX_InitLightPos(&light, view_dir.x * 100000.0f, view_dir.y * 100000.0f, view_dir.z * 100000.0f);
    GX_InitLightColor(&light, k_light);
    GX_LoadLightObj(&light, GX_LIGHT0);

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
    bool textured =
        b->texture != NO_TEXTURE && m->texture_loaded[b->texture] && (b->attributes & ATTR_UV);
    bool vertex_color = (b->attributes & ATTR_COLOR) != 0;
    bool lit = (b->attributes & ATTR_NORMAL) != 0;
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
    GXColor ambient = { add_clamped(AMBIENT, b->emissive[0]), add_clamped(AMBIENT, b->emissive[1]),
                        add_clamped(AMBIENT, b->emissive[2]), 255 };
    GXColor material = { b->diffuse[0], b->diffuse[1], b->diffuse[2], b->diffuse[3] };
    GX_SetChanCtrl(GX_COLOR0, (lit && !emissive_vertex) ? GX_ENABLE : GX_DISABLE, GX_SRC_REG,
                   mat_src, GX_LIGHT0, GX_DF_CLAMP, GX_AF_NONE);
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

void model_draw(const Model *m, Mtx view)
{
    const GmdHeader *h = m->header;
    if (!h)
        return;

    /* Positions are stored as center + scale x (16-bit value). */
    Mtx model, modelview;
    guMtxScale(model, h->scale, h->scale, h->scale);
    model[0][3] = h->center[0];
    model[1][3] = h->center[1];
    model[2][3] = h->center[2];
    guMtxConcat(view, model, modelview);
    GX_LoadPosMtxImm(modelview, GX_PNMTX0);
    /* Normals are stored unscaled, in model space: only the view turns them. */
    GX_LoadNrmMtxImm(view, GX_PNMTX0);

    GX_SetArray(GX_VA_POS, m->file + h->positions_offset, 6);
    if (h->normals_count)
        GX_SetArray(GX_VA_NRM, m->file + h->normals_offset, 3);
    if (h->colors_count)
        GX_SetArray(GX_VA_CLR0, m->file + h->colors_offset, 4);
    if (h->uvs_count)
        GX_SetArray(GX_VA_TEX0, m->file + h->uvs_offset, 4);

    for (int i = 0; i < h->batch_count; i++) {
        const GmdBatch *b = &m->batches[i];
        setup_batch(m, b);
        GX_CallDispList(m->file + b->list_offset, b->list_size);
        s_draw_calls++;
    }
}

void model_end(void)
{
    /* Back to what the 2D code assumes. */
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

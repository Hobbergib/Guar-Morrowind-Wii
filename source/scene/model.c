#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/console.h"
#include "core/log.h"
#include "core/settings.h"
#include "gfx/video.h"
#include "scene/assets.h"
#include "scene/actorsettle.h"
#include "scene/animkeys.h"
#include "scene/model.h"
#include "scene/normalmtx.h"
#include "scene/skinpose.h"

/* Models use vertex format 2; draw2d uses 0 and 1. The converter writes
 * this number into every display list command. */
#define MODEL_VTXFMT GX_VTXFMT2

#define ATTR_NORMAL 0x01
#define ATTR_COLOR  0x02
#define ATTR_UV     0x04
#define ATTR_MATRIX 0x08 /* skinned: each vertex starts with its matrix slot (scene/skinpose.h) */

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
static bool s_point_lights_on = true;
/* At most this many lamps and fires light one object, its strongest: each
 * costs the transform unit time for every vertex (Vivec, where the cantons'
 * huge meshes reach many: about 0.5 ms a light a frame). 3 looked the same
 * as 7 on the Wii there. */
static int s_max_point_lights = 3;
static bool s_geometry = true; /* off: models send their state but no triangles */
static bool s_culling = true;
/* The GPU clips triangles that cross the view's edges, which costs a lot on
 * the Wii (Raven Rock: 30 ms a frame with it, 9 without), so cells turn it
 * off for what's wholly inside the view. render.clipping off turns it off
 * for everything (debug: what crosses the near plane then draws wrongly). */
static bool s_clipping = true;
static bool s_clip_on = true; /* as last set */
/* Cut-outs (alpha tested) that also ask for blending, like most foliage:
 * blending them unsorted lets a leaf's soft edge hide the leaves behind it,
 * so by default they're only alpha tested (crisp edges, any order). */
static bool s_blend_cutouts = false;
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
    u32 collision_offset, collision_size; /* version 2: 0 if none */
    u32 skin_offset, skin_size;           /* version 3 (skinned models): 0 if none */
    u32 anim_offset, anim_size;           /* version 5 (animated models): 0 if none */
    u32 flags;                            /* version 5: GMD_FLAG_SKIN */
    u8 reserved2[4];
};

/* The collision section (tools/converter/collision.py). */
struct GmdCollision {
    f32 center[3]; /* positions are center + scale x step */
    f32 scale;
    f32 sphere_center[3];
    f32 sphere_radius;
    u16 vertex_count, triangle_count, node_count, flags;
    u32 vertices_offset, triangles_offset, nodes_offset; /* from the section's start */
    u8 reserved[12];
};
typedef struct GmdCollision GmdCollision;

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

_Static_assert(sizeof(struct GmdHeader) == 96, "the .gmd header is 96 bytes");
_Static_assert(sizeof(struct GmdCollision) == 64, "the .gmd collision header is 64 bytes");
_Static_assert(sizeof(BoxNode) == 16, "a collision tree node is 16 bytes");
_Static_assert(sizeof(struct GmdBatch) == 32, "a .gmd batch entry is 32 bytes");

static u32 s_draw_calls;
/* Whose rest-pose envelopes the skinned-model scratch below holds (that
 * model's file), or NULL: copies of a model drawn one after another (and
 * its solid and blended passes) share one posing. Forgotten each frame and
 * whenever models move or new ones load (forget_poses). */
static const u8 *s_posed;
/* Seconds of play: what animations run by (model_set_clock). */
static double s_clock;
/* Animated models posed since model_begin(), and in the frame before (the
 * anim command). */
static u32 s_animated_posed, s_animated_posed_last;

/* Animated models' envelopes this frame, by model and clock: the pose of an
 * animation a model plays by itself depends only on the clock (every copy
 * plays in step, as OpenMW's do, all on one time source), so each animated
 * model is posed once a frame however its copies and passes interleave with
 * other models'. Actors keep poses of their own (scene/actors.h). One pool
 * for the frame, emptied by model_begin: up to 24 models and 512 envelopes
 * between them (placed objects' animations need 4 at the median, 44 at
 * most); a model that doesn't fit is posed for each draw. .bss, about
 * 25 KB. */
#define POSE_CACHE_MODELS    24
#define POSE_CACHE_ENVELOPES 512
typedef struct PoseCacheEntry {
    const u8 *file;
    double clock;
    u16 first; /* its envelopes in s_pose_envelopes */
} PoseCacheEntry;
static PoseCacheEntry s_pose_cache[POSE_CACHE_MODELS];
static int s_pose_cache_count;
static u32 s_pose_cache_used; /* envelopes taken */
static SkinMtx s_pose_envelopes[POSE_CACHE_ENVELOPES];

static void forget_poses(void)
{
    s_posed = NULL;
    s_pose_cache_count = 0;
    s_pose_cache_used = 0;
}

static bool fail(const char *name, const char *why)
{
    log_warn("model", "%s: %s", name, why);
    return false;
}

static bool in_file(const Model *m, u32 offset, u32 size)
{
    return offset <= m->file_size && size <= m->file_size - offset;
}

/* Checks the collision section: its tables in the file, every index in
 * range (the loader's thread, once per model). */
static bool collision_valid(const Model *m, const GmdHeader *h)
{
    u32 at = h->collision_offset;
    if ((at & 31) || h->collision_size < sizeof(GmdCollision) || !in_file(m, at, h->collision_size))
        return false;
    const GmdCollision *c = (const GmdCollision *)(m->file + at);
    u32 size = h->collision_size;
    if (c->vertices_offset > size || c->vertex_count * 6u > size - c->vertices_offset ||
        c->triangles_offset > size || c->triangle_count * 6u > size - c->triangles_offset ||
        c->nodes_offset > size || c->node_count * 16u > size - c->nodes_offset ||
        ((c->triangles_offset | c->nodes_offset) & 1) || (c->nodes_offset & 3) || !c->node_count)
        return false;
    const u16(*tris)[3] = (const u16(*)[3])(m->file + at + c->triangles_offset);
    for (u32 i = 0; i < c->triangle_count; i++)
        if (tris[i][0] >= c->vertex_count || tris[i][1] >= c->vertex_count ||
            tris[i][2] >= c->vertex_count)
            return false;
    return boxtree_valid((const BoxNode *)(m->file + at + c->nodes_offset), c->node_count,
                         c->triangle_count);
}

bool model_collision(const Model *m, ModelCollision *out)
{
    if (!m->header || !m->header->collision_size)
        return false;
    const u8 *at = m->file + m->header->collision_offset;
    const GmdCollision *c = (const GmdCollision *)at;
    for (int k = 0; k < 3; k++) {
        out->center[k] = c->center[k];
        out->sphere_center[k] = c->sphere_center[k];
    }
    out->scale = c->scale;
    out->sphere_radius = c->sphere_radius;
    out->vertices = (const s16(*)[3])(at + c->vertices_offset);
    out->triangles = (const u16(*)[3])(at + c->triangles_offset);
    out->nodes = (const BoxNode *)(at + c->nodes_offset);
    out->vertex_count = c->vertex_count;
    out->triangle_count = c->triangle_count;
    out->node_count = c->node_count;
    return true;
}

/* A skinned batch's display list: every vertex's matrix slot (its first
 * byte; the indices after it are 16-bit) is one the batch loads, 3k for
 * palette entry k. */
static bool slots_valid(const Model *m, const GmdBatch *b, u32 palette_count)
{
    u32 stride = 1 + 2 * (1 + ((b->attributes & ATTR_NORMAL) != 0) +
                          ((b->attributes & ATTR_COLOR) != 0) + ((b->attributes & ATTR_UV) != 0));
    const u8 *p = m->file + b->list_offset, *end = p + b->list_size;
    while (p < end) {
        if (p[0] == GX_NOP) {
            p++;
            continue;
        }
        if (end - p < 3)
            return false;
        u32 count = (u32)(p[1] << 8 | p[2]);
        const u8 *v = p + 3;
        if ((u32)(end - v) / stride < count)
            return false;
        for (u32 k = 0; k < count; k++) {
            u8 slot = v[k * stride];
            if (slot % 3 != 0 || slot / 3 >= palette_count)
                return false;
        }
        p = v + count * stride;
    }
    return true;
}

/* The texture names follow the batch table, on a 32-byte boundary. */
static u32 names_offset(const GmdHeader *h)
{
    return (sizeof *h + h->batch_count * (u32)sizeof(GmdBatch) + 31) & ~31u;
}

bool model_parse(Model *m, u8 *file, u32 size, const char *name,
                 AssetId (*want)(const char *name, bool animation_set, void *ctx), void *ctx)
{
    memset(m, 0, sizeof *m);
    m->set_id = ASSET_NONE;
    m->file = file;
    m->file_size = size;
    const GmdHeader *h = (const GmdHeader *)file;
    if (size < sizeof *h || memcmp(h->magic, "GMDL", 4) != 0)
        return fail(name, "not a .gmd file");
    if (h->version != 2 && h->version != 3 && h->version != 5)
        return fail(name, "unsupported .gmd version (build the pack again)");
    m->batches = (const GmdBatch *)(file + sizeof *h);
    if (!in_file(m, sizeof *h, h->batch_count * (u32)sizeof(GmdBatch)) ||
        !in_file(m, h->positions_offset, h->positions_count * 6) ||
        !in_file(m, h->normals_offset, h->normals_count * 3) ||
        !in_file(m, h->colors_offset, h->colors_count * 4) ||
        !in_file(m, h->uvs_offset, h->uvs_count * 4))
        return fail(name, "damaged (an array is outside the file)");
    for (int i = 0; i < h->batch_count; i++) {
        const GmdBatch *b = &m->batches[i];
        if (!in_file(m, b->list_offset, b->list_size) || (b->list_offset | b->list_size) & 31)
            return fail(name, "damaged (a display list is outside the file)");
        if (b->texture != NO_TEXTURE && b->texture >= h->texture_count)
            return fail(name, "damaged (a batch uses a texture that isn't listed)");
        if (((b->attributes & ATTR_NORMAL) && !h->normals_count) ||
            ((b->attributes & ATTR_COLOR) && !h->colors_count) ||
            ((b->attributes & ATTR_UV) && !h->uvs_count))
            return fail(name, "damaged (a batch uses an array the file doesn't have)");
    }

    if (h->collision_size && !collision_valid(m, h))
        return fail(name, "damaged (its collision is outside the file)");

    /* A skinned model's skin: its batches with matrix slots, and only
     * those, have palettes. */
    SkinView skin;
    bool has_skin = h->version >= 3 && h->skin_size && in_file(m, h->skin_offset, h->skin_size) &&
                    !(h->skin_offset & 31) &&
                    skinpose_view(file + h->skin_offset, h->skin_size, h->batch_count, &skin);
    if (h->version >= 3 && !has_skin)
        return fail(name,
                    "damaged (its skin doesn't check out, or has more bones than Guar's limits)");
    /* An animated model's tracks, or its animation set, move its skeleton's
     * bones. */
    AnimView anim = { .set = NULL };
    if (h->version == 5 &&
        !(h->anim_size && in_file(m, h->anim_offset, h->anim_size) && !(h->anim_offset & 31) &&
          animkeys_view(file + h->anim_offset, h->anim_size, skin.header->bone_count, &anim)))
        return fail(name, "damaged (its animation doesn't check out)");
    for (int i = 0; i < h->batch_count; i++) {
        bool matrix = (m->batches[i].attributes & ATTR_MATRIX) != 0;
        if (matrix != (has_skin && skin.palettes[i].count > 0))
            return fail(name, "damaged (a skinned batch without its matrices)");
        if (matrix && !slots_valid(m, &m->batches[i], skin.palettes[i].count))
            return fail(name, "damaged (a skinned batch uses a matrix it doesn't load)");
    }

    /* Texture names: a length byte, then the name. All are checked before
     * any is wanted, so a damaged file holds no references. */
    u32 first = names_offset(h), pos = first;
    for (int i = 0; i < h->texture_count; i++) {
        if (pos >= size || file[pos] == 0 || !in_file(m, pos + 1, file[pos]))
            return fail(name, "damaged (texture names run past the end)");
        pos += 1 + file[pos];
    }
    /* Each name takes at least two bytes, so id i (two bytes at 2i) never
     * reaches name i + 1, and name i is copied out before its id is
     * written. */
    AssetId *ids = (AssetId *)(file + first);
    pos = first;
    for (int i = 0; i < h->texture_count; i++) {
        char texture[256];
        u8 length = file[pos];
        memcpy(texture, file + pos + 1, length);
        texture[length] = '\0';
        pos += 1 + length;
        ids[i] = want ? want(texture, false, ctx) : ASSET_NONE;
    }
    if (anim.set && want)
        m->set_id = want(anim.set, true, ctx);
    m->header = h;
    m->texture_ids = ids;
    return true;
}

void model_rebase(Model *m, u8 *file)
{
    forget_poses();
    m->file = file;
    m->header = (const GmdHeader *)file;
    m->batches = (const GmdBatch *)(file + sizeof(GmdHeader));
    m->texture_ids = (const AssetId *)(file + names_offset(m->header));
}

void model_forget_gpu_caches(void)
{
    forget_poses();
    GX_InvVtxCache();
    GX_InvalidateTexAll();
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

static void cmd_anim(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    console_printf("play clock %.2f s; animated models posed last frame: %u", s_clock,
                   (unsigned)s_animated_posed_last);
    console_printf("creatures put on the ground: %u", (unsigned)actorsettle_count());
}

void model_init(void)
{
    console_add_command("anim", "anim              the play clock and the animated models posed",
                        cmd_anim);
    settings_add_bool("render.textures", &s_textures, "draw textures (off: colors and light only)");
    settings_add_bool("render.lighting", &s_lighting, "light models (off: full brightness)");
    settings_add_bool("render.fog", &s_fog, "draw fog");
    settings_add_bool("render.wireframe", &s_wireframe, "draw triangle edges as lines (cells)");
    settings_add_bool("render.blend_cutouts", &s_blend_cutouts,
                      "blend alpha-tested batches too (soft leaf edges, but halos)");
    settings_add_bool("render.point_lights", &s_point_lights_on,
                      "light objects with lamps and fires too (off: the sun and ambient only)");
    settings_add_int("render.max_point_lights", &s_max_point_lights, 0, 7,
                     "the most lamps and fires that light one object (fewer: faster)");
    settings_add_bool("render.clipping", &s_clipping,
                      "clip what crosses the view's edges (off: faster, can draw wrongly)");
    settings_add_bool("render.culling", &s_culling,
                      "skip objects outside the view (off: draw them all, to find wrong culling)");
    settings_add_bool("render.geometry", &s_geometry,
                      "send models' triangles (off: only their state, to time the CPU's part)");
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
    forget_poses();
    s_animated_posed_last = s_animated_posed;
    s_animated_posed = 0;
    GX_SetClipMode(s_clipping ? GX_CLIP_ENABLE : GX_CLIP_DISABLE);
    s_clip_on = s_clipping;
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
    /* A copy of the texture object, as drawing changes its wrap mode. */
    GXTexObj tex;
    bool repeats = false;
    bool textured = s_textures && b->texture != NO_TEXTURE && (b->attributes & ATTR_UV) &&
                    assets_texture(m->texture_ids[b->texture], &tex, &repeats);
    bool vertex_color = (b->attributes & ATTR_COLOR) != 0;
    bool lit = s_lighting && (b->attributes & ATTR_NORMAL) != 0;
    u8 mat_src = vertex_color ? GX_SRC_VTX : GX_SRC_REG;

    /* Vertex descriptor: indexed attributes, in the converter's order
     * (a skinned vertex's matrix slot first, a byte). */
    GX_ClearVtxDesc();
    if (b->attributes & ATTR_MATRIX)
        GX_SetVtxDesc(GX_VA_PTNMTXIDX, GX_DIRECT);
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
        if (repeats) {
            /* NIF wrap modes: bit 1 repeats S, bit 0 repeats T. */
            GX_InitTexObjWrapMode(&tex, (b->wrap & 2) ? GX_REPEAT : GX_CLAMP,
                                  (b->wrap & 1) ? GX_REPEAT : GX_CLAMP);
        }
        GX_LoadTexObj(&tex, GX_TEXMAP0);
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

    bool test = (b->alpha_flags & ALPHA_TEST) != 0;
    bool blend = (b->alpha_flags & ALPHA_BLEND) != 0 && (!test || s_blend_cutouts);
    if (test) {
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

    /* Depth writes follow NiZBufferProperty, as in OpenMW, except purely
     * blended batches (no alpha test): objects are sorted farthest first
     * (cell_draw_blended()) but not the triangles within one, so writing
     * depth would let a soft edge hide what's behind it in the same object.
     * Foliage has an alpha test and writes depth (and by default isn't
     * blended: see s_blend_cutouts); the converter gives blended batches
     * with 1-bit cut-out textures one (test_blended_cutouts() in mesh.py). */
    bool depth_test = !(b->render_flags & RENDER_NO_DEPTH_TEST);
    bool depth_write = !(b->render_flags & RENDER_NO_DEPTH_WRITE) && !(blend && !test);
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
     * the world's (scene/normalmtx.h) and the view's. */
    if (world) {
        Mtx rotation, normal;
        normal_matrix(world, rotation);
        guMtxConcat(view, rotation, normal);
        GX_LoadNrmMtxImm(normal, GX_PNMTX0);
    } else {
        GX_LoadNrmMtxImm(view, GX_PNMTX0);
    }
}

/* Scratch for a skinned model's matrices: the bones (their locals, posed
 * by an animation, and their world), their bindings and the envelopes
 * (.bss, about 46 KB; worked out for each skinned model drawn). */
static SkinMtx s_bone_local[SKINPOSE_MAX_BONES];
static SkinMtx s_bone_world[SKINPOSE_MAX_BONES];
static SkinMtx s_binding[SKINPOSE_MAX_BINDINGS];
static SkinMtx s_envelope[SKINPOSE_MAX_ENVELOPES];

/* Loads a skinned batch's envelopes into GX_PNMTX0 onward: each places
 * the batch's skin-space vertices (envelope x the file's center and scale),
 * then the world and the view, as load_matrices() does for the rest. */
static void load_palette(const Model *m, const SkinPalette *palette, const SkinMtx *envelopes,
                         Mtx view, Mtx world)
{
    const GmdHeader *h = m->header;
    Mtx local, placed_view, normal_view;
    guMtxScale(local, h->scale, h->scale, h->scale);
    local[0][3] = h->center[0];
    local[1][3] = h->center[1];
    local[2][3] = h->center[2];
    if (world) {
        guMtxConcat(view, world, placed_view);
        Mtx rotation;
        normal_matrix(world, rotation);
        guMtxConcat(view, rotation, normal_view);
    } else {
        guMtxCopy(view, placed_view);
        guMtxCopy(view, normal_view);
    }
    for (int k = 0; k < palette->count; k++) {
        Mtx envelope, skinned, position;
        memcpy(envelope, envelopes[palette->envelopes[k]], sizeof(Mtx));
        guMtxConcat(envelope, local, skinned);
        guMtxConcat(placed_view, skinned, position);
        GX_LoadPosMtxImm(position, GX_PNMTX0 + 3 * k);
        /* Normals: the envelope's turn, its (blended) scale divided out. */
        f32 scale = sqrtf(envelope[0][0] * envelope[0][0] + envelope[1][0] * envelope[1][0] +
                          envelope[2][0] * envelope[2][0]);
        f32 inv = scale > 1e-6f ? 1.0f / scale : 1.0f;
        Mtx turn, normal;
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 3; c++)
                turn[r][c] = envelope[r][c] * inv;
            turn[r][3] = 0.0f;
        }
        guMtxConcat(normal_view, turn, normal);
        GX_LoadNrmMtxImm(normal, GX_PNMTX0 + 3 * k);
    }
}

int model_envelopes(const Model *m)
{
    if (!m->header || !m->header->skin_size || m->header->version < 3)
        return 0;
    SkinView skin;
    skinpose_point(m->file + m->header->skin_offset, &skin);
    return skin.header->envelope_count;
}

/* The model's skeleton with its own animations at the clock and, if it's
 * given a set, at that time of the group. */
static void pose(const Model *m, const SkinView *skin, const AnimSet *set, AnimGroupId group,
                 f32 time, SkinMtx *envelopes)
{
    AnimView anim;
    animkeys_point(m->file + m->header->anim_offset, &anim);
    skinpose_locals(skin, s_bone_local);
    animkeys_pose(&anim, s_clock, s_bone_local);
    if (set && anim.set_map)
        animset_pose(set, group, time, anim.set_map, skin->header->bone_count, s_bone_local);
    skinpose_posed(skin, (const SkinMtx *)s_bone_local, s_bone_world, s_binding, envelopes);
    s_posed = NULL; /* the scratch bones hold this pose now, not a rest pose */
    s_animated_posed++;
}

void model_pose(const Model *m, const AnimSet *set, AnimGroupId group, f32 time, SkinMtx *envelopes)
{
    if (!m->header || m->header->version != 5)
        return;
    SkinView skin;
    skinpose_point(m->file + m->header->skin_offset, &skin);
    pose(m, &skin, set, group, time, envelopes);
}

/* The time in a group that has gone round and round since clock 0. */
static f32 looped(const GanGroup *g, double clock)
{
    double span = (double)g->loop_stop - (double)g->loop_start;
    if (clock < (double)g->loop_stop || span <= 0.0)
        return clock < (double)g->loop_stop ? (f32)clock : g->loop_start;
    return (f32)((double)g->loop_start + fmod(clock - (double)g->loop_stop, span));
}

/* An animated model's envelopes at this clock: from the pose cache, or
 * posed now (into the scratch, then kept if it fits). An actor's that
 * nobody poses (the model viewer's) stands in its idle. */
static const SkinMtx *posed_animation(const Model *m, const SkinView *skin)
{
    for (int i = 0; i < s_pose_cache_count; i++)
        if (s_pose_cache[i].file == m->file && s_pose_cache[i].clock == s_clock)
            return (const SkinMtx *)&s_pose_envelopes[s_pose_cache[i].first];
    const AnimSet *set = assets_animset(m->set_id);
    const GanGroup *idle = set ? animset_group(set, ANIM_IDLE) : NULL;
    pose(m, skin, idle ? set : NULL, ANIM_IDLE, idle ? looped(idle, s_clock) : 0.0f, s_envelope);
    u16 count = skin->header->envelope_count;
    if (s_pose_cache_count == POSE_CACHE_MODELS || count > POSE_CACHE_ENVELOPES - s_pose_cache_used)
        return (const SkinMtx *)s_envelope;
    PoseCacheEntry *entry = &s_pose_cache[s_pose_cache_count++];
    entry->file = m->file;
    entry->clock = s_clock;
    entry->first = (u16)s_pose_cache_used;
    s_pose_cache_used += count;
    memcpy(&s_pose_envelopes[entry->first], s_envelope, count * sizeof(SkinMtx));
    return (const SkinMtx *)&s_pose_envelopes[entry->first];
}

void model_draw_pass(const Model *m, Mtx view, Mtx world, ModelPass pass)
{
    model_draw_posed(m, view, world, pass, NULL);
}

void model_draw_posed(const Model *m, Mtx view, Mtx world, ModelPass pass, const SkinMtx *envelopes)
{
    const GmdHeader *h = m->header;
    if (!h || (pass != MODEL_PASS_ALL && !model_has_pass(m, pass)))
        return;
    load_matrices(m, view, world);
    SkinView skin;
    bool skin_found = false;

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
        bool matrix = (b->attributes & ATTR_MATRIX) != 0;
        if (matrix) {
            /* The model's envelopes: those it's given, or with its bones at
             * rest or posed by its animation at this clock, unless they're
             * posed already; then this batch's into the slots. model_parse
             * checked the skin and the animation. */
            if (!skin_found) {
                skinpose_point(m->file + h->skin_offset, &skin);
                skin_found = true;
            }
            if (!envelopes && h->version == 5) {
                envelopes = posed_animation(m, &skin);
            } else if (!envelopes) {
                if (s_posed != m->file) {
                    skinpose_rest(&skin, s_bone_world, s_binding, s_envelope);
                    s_posed = m->file;
                }
                envelopes = (const SkinMtx *)s_envelope;
            }
            load_palette(m, &skin.palettes[i], envelopes, view, world);
        }
        setup_batch(m, b);
        if (s_geometry)
            GX_CallDispList(m->file + b->list_offset, b->list_size);
        s_draw_calls++;
        if (matrix) {
            /* Back to one matrix in slot 0 for what's drawn next. */
            GX_SetCurrentMtx(GX_PNMTX0);
            load_matrices(m, view, world);
        }
    }
}

void model_set_clock(double seconds)
{
    s_clock = seconds;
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

void model_set_clipping(bool on)
{
    on = on && s_clipping;
    if (on != s_clip_on) {
        GX_SetClipMode(on ? GX_CLIP_ENABLE : GX_CLIP_DISABLE);
        s_clip_on = on;
    }
}

bool model_culling_wanted(void)
{
    return s_culling;
}

int model_point_lights_max(void)
{
    return s_point_lights_on ? s_max_point_lights : 0;
}

/* The display lists' commands (formats.md): strips and triangle lists of
 * vertices, each a position index then the batch's other indices. Calls
 * edge(a, b) for every triangle edge, by position index. */
static void each_edge(const Model *m, void (*edge)(u16, u16, void *), void *ctx)
{
    for (int i = 0; i < m->header->batch_count; i++) {
        const GmdBatch *b = &m->batches[i];
        if (b->attributes & ATTR_MATRIX)
            continue; /* skin-space positions: the wireframe has one matrix, so
                       * skinned batches aren't in it (docs/status.md) */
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

bool model_build_wireframe(const Model *m, Arena *arena, u8 **list, u32 *size)
{
    if (!m->header)
        return false;
    LineWriter count = { 0 };
    each_edge(m, put_edge, &count);
    if (count.size == 0)
        return false;
    u32 padded = (count.size + 31) & ~31u;
    u8 *out = arena_alloc(arena, padded, 32);
    if (!out)
        return false;
    LineWriter w = { .out = out };
    each_edge(m, put_edge, &w);
    out[w.header + 1] = (u8)(w.in_command >> 8);
    out[w.header + 2] = (u8)w.in_command;
    memset(out + w.size, GX_NOP, padded - w.size);
    DCFlushRange(out, padded);
    *list = out;
    *size = padded;
    return true;
}

void model_draw_wireframe(const Model *m, u8 *list, u32 size, Mtx view, Mtx world)
{
    if (!m->header || !list)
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
    GX_CallDispList(list, size);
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
    GX_SetClipMode(GX_CLIP_ENABLE);
    s_clip_on = true;
}

u32 model_take_draw_calls(void)
{
    u32 calls = s_draw_calls;
    s_draw_calls = 0;
    return calls;
}

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "core/checksum.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "scene/assets.h"
#include "scene/terrain.h"

#define LAND_SIZE   65 /* vertices per side */
#define QUADS       64
#define RING        66 /* quads per side with the neighbors' edges */
#define QUAD_SIZE   128.0f
#define HEIGHT_UNIT 8.0f /* heights are stored / 8 */
#define CELL_SIZE   8192.0f
#define CHUNKS      4 /* per side */
#define CHUNK_QUADS (QUADS / CHUNKS)
#define MAX_LAYERS  4
#define NO_LAYER    0xFF
#define MAX_KEYS    64 /* different texture sets in one chunk */

/* Terrain uses vertex format 3 (models 2, draw2d 0 and 1). */
#define TERRAIN_VTXFMT GX_VTXFMT3

#define GTR_FLAG_COLORS 0x0001

/* The file layout, big-endian like the Wii, so these overlay the file. */
struct GtrHeader {
    char magic[4];
    u16 version;
    u16 flags;
    s32 x, y;
    u16 texture_count;
    u16 reserved;
    u32 heights_offset;
    u32 normals_offset;
    u32 colors_offset;
    u32 quads_offset;
    u32 names_offset;
    f32 min_height, max_height;
    u8 reserved2[16];
};

_Static_assert(sizeof(struct GtrHeader) == 64, "the .gtr header is 64 bytes");

struct TerrainBatch {
    u8 *list;
    u32 size;
    f32 center[3]; /* the chunk's bounding sphere, world space */
    f32 radius;
    u8 layers[MAX_LAYERS]; /* texture indices, or NO_LAYER */
    u8 layer_count;
    u32 triangles;
};

/* Each quad's four (or fewer) textures, packed into a u32, while building.
 * Cells load one at a time, on the cell loader's thread
 * (world/cellslots.c), so one static buffer will do. */
static u32 s_quad_keys[QUADS * QUADS];

static bool fail(const char *name, const char *why)
{
    log_warn("terrain", "%s: %s", name, why);
    return false;
}

static const u8 *ring_at(const Terrain *t)
{
    return t->file + t->header->quads_offset;
}

/* The textures in the 3 x 3 quads around a quad: every texture the blend
 * at its corners can use. Sorted, so equal sets get equal keys. */
static u32 quad_key(const u8 *ring, int qx, int qy)
{
    u8 layers[9];
    int count = 0;
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            u8 tex = ring[(qy + dy + 1) * RING + qx + dx + 1];
            bool seen = false;
            for (int i = 0; i < count; i++)
                seen |= layers[i] == tex;
            if (!seen)
                layers[count++] = tex;
        }
    }
    for (int i = 1; i < count; i++) /* insertion sort */
        for (int j = i; j > 0 && layers[j - 1] > layers[j]; j--) {
            u8 tmp = layers[j];
            layers[j] = layers[j - 1];
            layers[j - 1] = tmp;
        }
    /* The texture grid is 4 quads wide, so there are at most 4; keep the
     * first 4 if a damaged file says otherwise. */
    u32 key = 0xFFFFFFFFu;
    for (int i = 0; i < count && i < MAX_LAYERS; i++)
        key = (key & ~(0xFFu << (8 * i))) | ((u32)layers[i] << (8 * i));
    return key;
}

static u8 key_layer(u32 key, int i)
{
    return (u8)(key >> (8 * i));
}

static int key_count(u32 key)
{
    int n = 0;
    while (n < MAX_LAYERS && key_layer(key, n) != NO_LAYER)
        n++;
    return n;
}

/* Bytes per vertex in a display list: position, normal, and color indices
 * (the arrays are parallel), then the blend weights as a direct RGBA color. */
static u32 vertex_size(const Terrain *t)
{
    return (t->header->flags & GTR_FLAG_COLORS) ? 10 : 8;
}

/* Runs of quads in one row of a chunk that share a key: each is a strip. */
static u32 batch_size(const Terrain *t, int chunk_x, int chunk_y, u32 key, u32 *triangles)
{
    u32 size = 0;
    *triangles = 0;
    for (int qy = chunk_y * CHUNK_QUADS; qy < (chunk_y + 1) * CHUNK_QUADS; qy++) {
        int run = 0;
        for (int qx = chunk_x * CHUNK_QUADS; qx <= (chunk_x + 1) * CHUNK_QUADS; qx++) {
            bool in = qx < (chunk_x + 1) * CHUNK_QUADS && s_quad_keys[qy * QUADS + qx] == key;
            if (in) {
                run++;
                continue;
            }
            if (run) {
                size += 3 + (u32)(2 * run + 2) * vertex_size(t);
                *triangles += (u32)(2 * run);
            }
            run = 0;
        }
    }
    return size;
}

static u8 *put_u16(u8 *p, u16 v)
{
    p[0] = (u8)(v >> 8);
    p[1] = (u8)v;
    return p + 2;
}

static u8 *put_vertex(const Terrain *t, u8 *p, int vx, int vy, u32 key)
{
    u16 index = (u16)(vy * LAND_SIZE + vx);
    p = put_u16(p, index); /* position */
    p = put_u16(p, index); /* normal */
    if (t->header->flags & GTR_FLAG_COLORS)
        p = put_u16(p, index); /* color */
    /* Each layer's weight: how many of the four quads around the vertex
     * use it (OpenMW's blend map, sampled per vertex). */
    const u8 *ring = ring_at(t);
    u8 around[4] = {
        ring[vy * RING + vx],
        ring[vy * RING + vx + 1],
        ring[(vy + 1) * RING + vx],
        ring[(vy + 1) * RING + vx + 1],
    };
    for (int i = 0; i < MAX_LAYERS; i++) {
        u8 layer = key_layer(key, i);
        int count = 0;
        for (int k = 0; k < 4; k++)
            count += layer != NO_LAYER && around[k] == layer;
        *p++ = (u8)(count == 4 ? 255 : count * 64);
    }
    return p;
}

static void write_batch(const Terrain *t, int chunk_x, int chunk_y, u32 key, u8 *out)
{
    u8 *p = out;
    for (int qy = chunk_y * CHUNK_QUADS; qy < (chunk_y + 1) * CHUNK_QUADS; qy++) {
        int start = -1;
        for (int qx = chunk_x * CHUNK_QUADS; qx <= (chunk_x + 1) * CHUNK_QUADS; qx++) {
            bool in = qx < (chunk_x + 1) * CHUNK_QUADS && s_quad_keys[qy * QUADS + qx] == key;
            if (in && start < 0)
                start = qx;
            if (in || start < 0)
                continue;
            /* A strip along the row: top, bottom, top, bottom; with GX's
             * flipped odd triangles every one is counterclockwise from above. */
            int run = qx - start;
            *p++ = GX_TRIANGLESTRIP | TERRAIN_VTXFMT;
            p = put_u16(p, (u16)(2 * run + 2));
            for (int x = start; x <= qx; x++) {
                p = put_vertex(t, p, x, qy + 1, key);
                p = put_vertex(t, p, x, qy, key);
            }
            start = -1;
        }
    }
}

static const s16 *heights(const Terrain *t)
{
    return (const s16 *)(t->file + t->header->heights_offset);
}

static void chunk_bounds(const Terrain *t, int chunk_x, int chunk_y, TerrainBatch *b)
{
    const s16 *h = heights(t);
    s16 lo = 32767, hi = -32768;
    for (int vy = chunk_y * CHUNK_QUADS; vy <= (chunk_y + 1) * CHUNK_QUADS; vy++)
        for (int vx = chunk_x * CHUNK_QUADS; vx <= (chunk_x + 1) * CHUNK_QUADS; vx++) {
            s16 v = h[vy * LAND_SIZE + vx];
            lo = v < lo ? v : lo;
            hi = v > hi ? v : hi;
        }
    f32 half = CHUNK_QUADS * QUAD_SIZE * 0.5f;
    f32 half_z = (hi - lo) * HEIGHT_UNIT * 0.5f;
    b->center[0] = t->header->x * CELL_SIZE + (chunk_x * CHUNK_QUADS) * QUAD_SIZE + half;
    b->center[1] = t->header->y * CELL_SIZE + (chunk_y * CHUNK_QUADS) * QUAD_SIZE + half;
    b->center[2] = (lo + hi) * HEIGHT_UNIT * 0.5f;
    b->radius = sqrtf(2.0f * half * half + half_z * half_z);
}

/* What the GPU and terrain_height() read: the file, positions, lists. */
static u32 terrain_checksum(const Terrain *t)
{
    u32 sum = checksum_add(CHECKSUM_START, t->file, t->file_size);
    sum = checksum_add(sum, t->positions, LAND_SIZE * LAND_SIZE * 3 * sizeof(s16));
    for (int i = 0; i < t->batch_count; i++)
        sum = checksum_add(sum, t->batches[i].list, t->batches[i].size);
    return sum;
}

bool terrain_load(Terrain *t, int x, int y, Arena *arena)
{
    memset(t, 0, sizeof *t);
    t->cell_x = x;
    t->cell_y = y;
    char name[64];
    snprintf(name, sizeof name, "terrain/%d,%d.gtr", x, y);
    t->file = gamedata_load(name, arena, &t->file_size);
    if (!t->file)
        return false; /* no land here: not an error */
    const GtrHeader *h = (const GtrHeader *)t->file;
    if (t->file_size < sizeof *h || memcmp(h->magic, "GTER", 4) != 0)
        return fail(name, "not a .gtr file");
    if (h->version != 1)
        return fail(name, "unsupported .gtr version (build the pack again)");
    u32 n = LAND_SIZE * LAND_SIZE;
    if (h->heights_offset + n * 2 > t->file_size || h->normals_offset + n * 3 > t->file_size ||
        ((h->flags & GTR_FLAG_COLORS) && h->colors_offset + n * 3 > t->file_size) ||
        h->quads_offset + RING * RING > t->file_size || h->names_offset > t->file_size ||
        (h->heights_offset & 1))
        return fail(name, "damaged (an array is outside the file)");
    t->header = h;

    /* Positions: the grid, with height / 8, in 16 bits; the model matrix
     * scales them (128 across, 8 up). */
    t->positions = arena_alloc(arena, n * 3 * sizeof(s16), 32);
    t->texture_count = h->texture_count;
    t->texture_ids = arena_alloc(arena, sizeof(AssetId) * (size_t)(t->texture_count + 1), 4);
    if (!t->positions || !t->texture_ids)
        return fail(name, "no room in the arena");
    const s16 *hs = heights(t);
    for (int vy = 0; vy < LAND_SIZE; vy++)
        for (int vx = 0; vx < LAND_SIZE; vx++) {
            s16 *p = &t->positions[3 * (vy * LAND_SIZE + vx)];
            p[0] = (s16)vx;
            p[1] = (s16)vy;
            p[2] = hs[vy * LAND_SIZE + vx];
        }
    DCFlushRange(t->positions, n * 3 * sizeof(s16));

    /* Texture names: checked now, wanted once the mesh is built, so land
     * that fails holds no references. */
    u32 pos = h->names_offset;
    for (int i = 0; i < t->texture_count; i++) {
        if (pos >= t->file_size || pos + 1 + t->file[pos] > t->file_size)
            return fail(name, "damaged (texture names run past the end)");
        t->texture_ids[i] = ASSET_NONE;
        pos += 1 + t->file[pos];
    }

    /* Each quad's textures, then one batch per chunk and texture set. */
    const u8 *ring = ring_at(t);
    for (int qy = 0; qy < QUADS; qy++)
        for (int qx = 0; qx < QUADS; qx++)
            s_quad_keys[qy * QUADS + qx] = quad_key(ring, qx, qy);
    u32 chunk_keys[CHUNKS * CHUNKS][MAX_KEYS];
    int chunk_key_count[CHUNKS * CHUNKS] = { 0 };
    int total = 0;
    for (int c = 0; c < CHUNKS * CHUNKS; c++) {
        int cx = c % CHUNKS, cy = c / CHUNKS;
        for (int qy = cy * CHUNK_QUADS; qy < (cy + 1) * CHUNK_QUADS; qy++)
            for (int qx = cx * CHUNK_QUADS; qx < (cx + 1) * CHUNK_QUADS; qx++) {
                u32 key = s_quad_keys[qy * QUADS + qx];
                bool seen = false;
                for (int k = 0; k < chunk_key_count[c]; k++)
                    seen |= chunk_keys[c][k] == key;
                if (!seen && chunk_key_count[c] < MAX_KEYS)
                    chunk_keys[c][chunk_key_count[c]++] = key;
            }
        total += chunk_key_count[c];
    }
    t->batches = arena_alloc(arena, sizeof(TerrainBatch) * (size_t)total, 32);
    if (!t->batches)
        return fail(name, "no room in the arena for its batches");
    for (int c = 0; c < CHUNKS * CHUNKS; c++) {
        int cx = c % CHUNKS, cy = c / CHUNKS;
        for (int k = 0; k < chunk_key_count[c]; k++) {
            u32 key = chunk_keys[c][k], triangles;
            u32 size = batch_size(t, cx, cy, key, &triangles);
            u32 padded = (size + 31) & ~31u;
            u8 *list = arena_alloc(arena, padded, 32);
            if (!list)
                return fail(name, "no room in the arena for its display lists");
            write_batch(t, cx, cy, key, list);
            memset(list + size, 0, padded - size); /* GX_NOP */
            DCFlushRange(list, padded);
            TerrainBatch *b = &t->batches[t->batch_count++];
            b->list = list;
            b->size = padded;
            b->triangles = triangles;
            b->layer_count = (u8)key_count(key);
            for (int i = 0; i < MAX_LAYERS; i++)
                b->layers[i] = key_layer(key, i);
            chunk_bounds(t, cx, cy, b);
            if (b->radius > t->max_radius)
                t->max_radius = b->radius;
            t->triangles += triangles;
        }
    }
    t->checksum = terrain_checksum(t);

    /* The ground textures, shared with the cell's models (and the
     * neighbors') through the asset cache. */
    pos = h->names_offset;
    for (int i = 0; i < t->texture_count; i++) {
        char texture[256];
        u8 length = t->file[pos];
        memcpy(texture, t->file + pos + 1, length);
        texture[length] = '\0';
        t->texture_ids[i] = assets_want_texture(texture, name);
        pos += 1 + length;
    }
    return true;
}

bool terrain_assets_complete(const Terrain *t)
{
    return !t->header || assets_all_complete(t->texture_ids, t->texture_count);
}

void terrain_count_failures(Terrain *t)
{
    t->missing_textures = 0;
    for (int i = 0; i < t->texture_count; i++)
        t->missing_textures += assets_failed(t->texture_ids[i]);
}

void terrain_release(Terrain *t)
{
    if (t->header)
        assets_release_all(t->texture_ids, t->texture_count);
}

bool terrain_intact(const Terrain *t)
{
    return !t->header || terrain_checksum(t) == t->checksum;
}

bool terrain_height(const Terrain *t, f32 x, f32 y, f32 *height)
{
    if (!t->header)
        return false;
    f32 fx = (x - t->header->x * CELL_SIZE) / QUAD_SIZE;
    f32 fy = (y - t->header->y * CELL_SIZE) / QUAD_SIZE;
    if (fx < 0.0f || fy < 0.0f || fx > QUADS || fy > QUADS)
        return false;
    int ix = fx >= QUADS ? QUADS - 1 : (int)fx, iy = fy >= QUADS ? QUADS - 1 : (int)fy;
    f32 ax = fx - ix, ay = fy - iy;
    const s16 *h = heights(t);
    f32 h00 = h[iy * LAND_SIZE + ix], h10 = h[iy * LAND_SIZE + ix + 1];
    f32 h01 = h[(iy + 1) * LAND_SIZE + ix], h11 = h[(iy + 1) * LAND_SIZE + ix + 1];
    /* On the triangle the point is in: the quad splits along
     * (ix, iy)-(ix + 1, iy + 1), as it's drawn and collided with. */
    f32 on = ay > ax ? h00 + (h11 - h01) * ax + (h01 - h00) * ay
                     : h00 + (h10 - h00) * ax + (h11 - h10) * ay;
    *height = on * HEIGHT_UNIT;
    return true;
}

int terrain_collect_collision(const Terrain *t, const f32 lo[3], const f32 hi[3],
                              const f32 origin[3], PhysTri *out, int max)
{
    if (!t->header || max <= 0)
        return 0;
    f32 x0 = (f32)t->header->x * CELL_SIZE, y0 = (f32)t->header->y * CELL_SIZE;
    int qx0 = (int)floorf((lo[0] - x0) / QUAD_SIZE), qx1 = (int)floorf((hi[0] - x0) / QUAD_SIZE);
    int qy0 = (int)floorf((lo[1] - y0) / QUAD_SIZE), qy1 = (int)floorf((hi[1] - y0) / QUAD_SIZE);
    if (qx0 < 0)
        qx0 = 0;
    if (qy0 < 0)
        qy0 = 0;
    if (qx1 > QUADS - 1)
        qx1 = QUADS - 1;
    if (qy1 > QUADS - 1)
        qy1 = QUADS - 1;
    const s16 *h = heights(t);
    int n = 0;
    for (int qy = qy0; qy <= qy1; qy++) {
        for (int qx = qx0; qx <= qx1; qx++) {
            V3 c[4]; /* (qx, qy), (qx + 1, qy), (qx, qy + 1), (qx + 1, qy + 1) */
            f32 top = -1e30f, bottom = 1e30f;
            for (int k = 0; k < 4; k++) {
                int vx = qx + (k & 1), vy = qy + (k >> 1);
                c[k].x = x0 + (f32)vx * QUAD_SIZE - origin[0];
                c[k].y = y0 + (f32)vy * QUAD_SIZE - origin[1];
                c[k].z = (f32)h[vy * LAND_SIZE + vx] * HEIGHT_UNIT - origin[2];
                top = fmaxf(top, c[k].z);
                bottom = fminf(bottom, c[k].z);
            }
            if (top < lo[2] - origin[2] || bottom > hi[2] - origin[2])
                continue;
            if (n + 2 > max)
                return n;
            /* Split along (qx, qy)-(qx + 1, qy + 1), as the strips draw it. */
            out[n++] = (PhysTri){ { c[0], c[3], c[2] } };
            out[n++] = (PhysTri){ { c[0], c[1], c[3] } };
        }
    }
    return n;
}

/* TEV: for each layer, previous + texture x its weight (the weights are
 * COLOR1's red, green, blue, and alpha; swap tables 1-3 spread one channel
 * over RGB), then x the light (COLOR0). */
static void setup_layers(const Terrain *t, const TerrainBatch *b)
{
    bool textures = model_textures_wanted();
    int n = b->layer_count;
    for (int i = 0; i < n; i++) {
        u8 stage = (u8)(GX_TEVSTAGE0 + i);
        u8 layer = b->layers[i];
        /* Ground textures are powers of two, so they repeat (the cache's
         * default for those) across the land. */
        GXTexObj tex;
        bool repeats;
        bool textured = textures && layer < t->texture_count &&
                        assets_texture(t->texture_ids[layer], &tex, &repeats);
        if (textured)
            GX_LoadTexObj(&tex, (u8)(GX_TEXMAP0 + i));
        GX_SetTevOrder(stage, GX_TEXCOORD0, textured ? (u8)(GX_TEXMAP0 + i) : GX_TEXMAP_NULL,
                       GX_COLOR1A1);
        GX_SetTevSwapMode(stage, i < 3 ? (u8)(GX_TEV_SWAP1 + i) : GX_TEV_SWAP0, GX_TEV_SWAP0);
        GX_SetTevColorIn(stage, GX_CC_ZERO, textured ? GX_CC_TEXC : GX_CC_ONE,
                         i < 3 ? GX_CC_RASC : GX_CC_RASA, i == 0 ? GX_CC_ZERO : GX_CC_CPREV);
        GX_SetTevColorOp(stage, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GX_SetTevAlphaIn(stage, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
        GX_SetTevAlphaOp(stage, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    }
    u8 last = (u8)(GX_TEVSTAGE0 + n);
    GX_SetTevOrder(last, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GX_SetTevSwapMode(last, GX_TEV_SWAP0, GX_TEV_SWAP0);
    GX_SetTevColorIn(last, GX_CC_ZERO, GX_CC_CPREV, GX_CC_RASC, GX_CC_ZERO);
    GX_SetTevColorOp(last, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GX_SetTevAlphaIn(last, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
    GX_SetTevAlphaOp(last, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GX_SetNumTevStages((u8)(n + 1));
}

void terrain_draw(const Terrain *t, Mtx view, const Frustum *f, CellDrawStats *stats)
{
    if (!t->header || t->batch_count == 0)
        return;
    const GtrHeader *h = t->header;
    bool colors = (h->flags & GTR_FLAG_COLORS) != 0;

    /* Grid units to the world: 128 across, 8 up, from the cell's corner.
     * Normals are already in world space: only the view turns them. */
    Mtx world, modelview;
    guMtxScale(world, QUAD_SIZE, QUAD_SIZE, HEIGHT_UNIT);
    world[0][3] = h->x * CELL_SIZE;
    world[1][3] = h->y * CELL_SIZE;
    guMtxConcat(view, world, modelview);
    GX_LoadPosMtxImm(modelview, GX_PNMTX0);
    GX_LoadNrmMtxImm(view, GX_PNMTX0);

    /* Texture coordinates from the grid: one repeat per 4 quads, as
     * OpenMW's 16 per cell. */
    Mtx tex = { { 0.25f, 0, 0, 0 }, { 0, 0.25f, 0, 0 }, { 0, 0, 1, 0 } };
    GX_LoadTexMtxImm(tex, GX_TEXMTX0, GX_MTX2x4);
    GX_SetNumTexGens(1);
    GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_POS, GX_TEXMTX0);

    GX_SetVtxAttrFmt(TERRAIN_VTXFMT, GX_VA_POS, GX_POS_XYZ, GX_S16, 0);
    GX_SetVtxAttrFmt(TERRAIN_VTXFMT, GX_VA_NRM, GX_NRM_XYZ, GX_S8, 6);
    GX_SetVtxAttrFmt(TERRAIN_VTXFMT, GX_VA_CLR0, GX_CLR_RGB, GX_RGB8, 0);
    GX_SetVtxAttrFmt(TERRAIN_VTXFMT, GX_VA_CLR1, GX_CLR_RGBA, GX_RGBA8, 0);
    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_INDEX16);
    GX_SetVtxDesc(GX_VA_NRM, GX_INDEX16);
    if (colors)
        GX_SetVtxDesc(GX_VA_CLR0, GX_INDEX16);
    GX_SetVtxDesc(GX_VA_CLR1, GX_DIRECT);
    GX_SetArray(GX_VA_POS, t->positions, 3 * sizeof(s16));
    GX_SetArray(GX_VA_NRM, t->file + h->normals_offset, 3);
    if (colors)
        GX_SetArray(GX_VA_CLR0, t->file + h->colors_offset, 3);

    /* COLOR0: the light on the vertex colors, with the sun; COLOR1: the
     * layer weights, as they are. */
    GX_SetNumChans(2);
    GX_SetChanCtrl(GX_COLOR0, model_lighting_wanted() ? GX_ENABLE : GX_DISABLE, GX_SRC_REG,
                   colors ? GX_SRC_VTX : GX_SRC_REG, GX_LIGHT7, GX_DF_CLAMP, GX_AF_SPOT);
    GX_SetChanCtrl(GX_ALPHA0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHTNULL, GX_DF_NONE,
                   GX_AF_NONE);
    GX_SetChanCtrl(GX_COLOR1, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE,
                   GX_AF_NONE);
    GX_SetChanCtrl(GX_ALPHA1, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE,
                   GX_AF_NONE);
    GX_SetChanAmbColor(GX_COLOR0A0, model_ambient());
    GX_SetChanMatColor(GX_COLOR0A0, (GXColor){ 255, 255, 255, 255 });
    GX_SetTevSwapModeTable(GX_TEV_SWAP1, GX_CH_RED, GX_CH_RED, GX_CH_RED, GX_CH_ALPHA);
    GX_SetTevSwapModeTable(GX_TEV_SWAP2, GX_CH_GREEN, GX_CH_GREEN, GX_CH_GREEN, GX_CH_ALPHA);
    GX_SetTevSwapModeTable(GX_TEV_SWAP3, GX_CH_BLUE, GX_CH_BLUE, GX_CH_BLUE, GX_CH_ALPHA);

    GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GX_SetZCompLoc(GX_TRUE);
    GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
    GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GX_SetCullMode(GX_CULL_FRONT); /* counterclockwise front faces, as models */

    for (int i = 0; i < t->batch_count; i++) {
        const TerrainBatch *b = &t->batches[i];
        if (!frustum_sees(f, view, b->center, b->radius))
            continue;
        u32 planes = frustum_clip_planes(f, view, b->center, b->radius);
        model_set_clipping(planes != 0);
        setup_layers(t, b);
        GX_CallDispList(b->list, b->size);
        stats->terrain_batches++;
        stats->triangles += b->triangles;
        cell_count_clipped(stats, planes, b->triangles);
    }

    /* Back to what models and the 2D code expect. */
    for (int s = 0; s <= MAX_LAYERS; s++)
        GX_SetTevSwapMode((u8)(GX_TEVSTAGE0 + s), GX_TEV_SWAP0, GX_TEV_SWAP0);
    GX_SetNumChans(1);
    GX_SetNumTevStages(1);
}

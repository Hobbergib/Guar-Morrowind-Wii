/*
 * terrain.h - one exterior cell's land (.gtr, docs/formats.md), built and drawn.
 *
 * The pack stores land compactly (heights, normals, colors, and the ground
 * texture of every quad); loading builds the mesh, a regular 64 x 64 grid
 * of quads, in 4 x 4 chunks for culling. Ground textures blend over two
 * quads where they meet, as OpenMW's do. A quad's blend uses at most four
 * textures (the texture grid is 4 quads wide), so each chunk draws its
 * quads grouped by their four textures, in one pass: TEV adds texture x
 * weight for each, with the weights in a second vertex color (one per
 * channel), then multiplies by the light.
 *
 * Memory: everything lives in the arena passed to terrain_load(), next to
 * the cell: the file, the positions (25 KB), the display lists (about
 * 100 KB a cell), and textures not already in the cache.
 */
#ifndef GUAR_SCENE_TERRAIN_H
#define GUAR_SCENE_TERRAIN_H

#include <gccore.h>

#include "core/arena.h"
#include "scene/cell.h"
#include "scene/model.h"

typedef struct GtrHeader GtrHeader;
typedef struct TerrainBatch TerrainBatch;

typedef struct Terrain {
    u8 *file;
    size_t file_size;
    const GtrHeader *header;
    s16 *positions; /* 65 x 65 x (x, y, height / 8) */
    GXTexObj *textures;
    u8 *texture_loaded;
    int texture_count;
    int missing_textures;
    TerrainBatch *batches;
    int batch_count;
    u32 triangles;
    u32 checksum; /* of the file, positions and display lists (terrain_intact) */
    int cell_x, cell_y;
} Terrain;

/* Loads exterior cell (x, y)'s land from the pack and builds its mesh,
 * and lists its textures in cache. False when there's none, or (logged)
 * when it can't be used. Then, after texture_cache_load(),
 * terrain_take_textures() gives it its textures. Neither touches GX, so the
 * cell loader's thread calls them; only one thread may load land at a time
 * (a static buffer), and the main loop calls model_forget_gpu_caches()
 * before drawing it. */
bool terrain_load(Terrain *terrain, int x, int y, Arena *arena, TextureCache *cache);
void terrain_take_textures(Terrain *terrain, TextureCache *cache, Arena *arena);

/* Whether the land's data is as it loaded (the memcheck console command). */
bool terrain_intact(const Terrain *terrain);

/* The ground's height under a point (world units), or false off the cell. */
bool terrain_height(const Terrain *terrain, f32 x, f32 y, f32 *height);

/* Draws the visible chunks. Call between model_begin() and model_end(),
 * before the cell's objects. */
void terrain_draw(const Terrain *terrain, Mtx view, const Frustum *frustum, CellDrawStats *stats);

#endif

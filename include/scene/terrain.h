/*
 * terrain.h - one exterior cell's land (.gtr, docs/formats.md), built and drawn.
 *
 * The pack stores land compactly (heights, normals, colors, and the ground
 * texture of every quad); loading builds the mesh, a regular 64 x 64 grid
 * of quads split in OpenMW's checkerboard (physics/landgrid.h), drawn as
 * fans of four quads round a vertex, in 4 x 4 chunks for culling. Walking
 * meets the same triangles. Ground textures blend over two
 * quads where they meet, as OpenMW's do. A quad's blend uses at most four
 * textures (the texture grid is 4 quads wide), so each chunk draws its
 * quads grouped by their four textures, in one pass: TEV adds texture x
 * weight for each, with the weights in a second vertex color (one per
 * channel), then multiplies by the light.
 *
 * Memory: the arena passed to terrain_load(), next to the cell, holds the
 * file, the positions (25 KB), and the display lists (about 105 KB a
 * cell); the ground textures are in the shared asset cache
 * (scene/assets.h), held until terrain_release().
 */
#ifndef GUAR_SCENE_TERRAIN_H
#define GUAR_SCENE_TERRAIN_H

#include <gccore.h>

#include "core/arena.h"
#include "scene/cell.h"
#include "physics/sweep.h"
#include "scene/model.h"

typedef struct GtrHeader GtrHeader;
typedef struct TerrainBatch TerrainBatch;

typedef struct Terrain {
    u8 *file;
    size_t file_size;
    const GtrHeader *header;
    s16 *positions;       /* 65 x 65 x (x, y, height / 8) */
    AssetId *texture_ids; /* one per texture name */
    int texture_count;
    int missing_textures; /* terrain_count_failures() */
    TerrainBatch *batches;
    int batch_count;
    u32 triangles;
    f32 max_radius; /* the biggest chunk's bounding sphere */
    u32 checksum;   /* of the file, positions and display lists (terrain_intact) */
    int cell_x, cell_y;
} Terrain;

/* Loads exterior cell (x, y)'s land from the pack, builds its mesh, and
 * asks the asset cache for its textures. False when there's none, or
 * (logged) when it can't be used; then it holds no references. Touches no
 * GX state, so the cell loader's thread calls it; only one thread may load
 * land at a time (a static buffer), and the main loop calls
 * model_forget_gpu_caches() before drawing it. Draw it once
 * terrain_assets_complete(). */
bool terrain_load(Terrain *terrain, int x, int y, Arena *arena);
bool terrain_assets_complete(const Terrain *terrain);

/* Counts the textures missing, once complete. */
void terrain_count_failures(Terrain *terrain);

/* Lets go of the textures, once nothing draws the land. */
void terrain_release(Terrain *terrain);

/* Whether the land's data is as it loaded (the memcheck console command). */
bool terrain_intact(const Terrain *terrain);

/* The ground's height under a point (world units), or false off the cell. */
bool terrain_height(const Terrain *terrain, f32 x, f32 y, f32 *height);

/* The land's triangles inside the box lo..hi (world units), relative to
 * origin, for walking (physics/sweep.h): at most max into out; returns how
 * many. They're split as the land is drawn, in the order Bullet's box
 * sweeps meet OpenMW's (physics/landgrid.h). */
int terrain_collect_collision(const Terrain *terrain, const f32 lo[3], const f32 hi[3],
                              const f32 origin[3], PhysTri *out, int max);

/* The middle of the land as OpenMW's collision shape has it
 * (physics/sweep.h's PhysShape): the cell's, halfway between its lowest and
 * highest (BulletHelpers::getHeightfieldShift). */
V3 terrain_shape_center(const Terrain *terrain);

/* terrain_collect_collision for a Bullet ray (the thin line down when
 * placing an actor): split as Bullet's rays split OpenMW's land, the other
 * way (physics/landgrid.h). */
int terrain_collect_ray(const Terrain *terrain, const f32 lo[3], const f32 hi[3],
                        const f32 origin[3], PhysTri *out, int max);

/* Draws the visible chunks. Call between model_begin() and model_end(),
 * before the cell's objects. */
void terrain_draw(const Terrain *terrain, Mtx view, const Frustum *frustum, CellDrawStats *stats);

#endif

/*
 * landgrid.h - how a cell's 64 x 64 squares of land split into triangles:
 * as OpenMW's, in a checkerboard. OpenMW's land collision is Bullet's
 * btHeightfieldTerrainShape with setUseDiamondSubdivision(true)
 * (apps/openmw/mwphysics/heightfield.cpp), and its land is drawn the same
 * way (components/terrain/buffercache.cpp). A square whose x + y is even
 * splits along (x, y)-(x + 1, y + 1); an odd one along (x + 1, y)-(x, y + 1).
 *
 * Bullet's rays read the land split the other way round: its
 * btHeightfieldTerrainShape::performRaycast (ProcessTrianglesAction::exec)
 * takes (x, y)-(x + 1, y + 1) for an odd square, the diagonal its box
 * sweeps (processAllTriangles) take for an even one; so far in every
 * Bullet version (2.89 to 3.25). OpenMW's thin ray down when it places an
 * actor (MovementSolver::traceDown) is such a ray, so it meets
 * landgrid_collect_ray's triangles. (What the player faces isn't: OpenMW
 * finds that against its drawn land.)
 *
 * Every diagonal ends at two vertices whose x + y is even, so the four
 * squares around a vertex with x and y both odd are one triangle fan of
 * eight triangles: scene/terrain.c draws the land as those fans, collides
 * with the same triangles, and reads heights off them.
 *
 * Plain C with no libogc dependency, so tests/host and tools/physref check
 * it on a PC (physref against Bullet's own heightfield).
 */
#ifndef GUAR_PHYSICS_LANDGRID_H
#define GUAR_PHYSICS_LANDGRID_H

#include <stdbool.h>
#include <stdint.h>

#include "physics/sweep.h"

#define LANDGRID_VERTS     65 /* a side's vertices */
#define LANDGRID_QUADS     64 /* a side's squares */
#define LANDGRID_QUAD_SIZE 128.0f

/* Whether square (qx, qy) splits along (qx + 1, qy)-(qx, qy + 1). */
static inline bool landgrid_flipped(int qx, int qy)
{
    return ((qx + qy) & 1) != 0;
}

/* Square (qx, qy)'s two triangles as grid vertices, (x, y) each, in the
 * order Bullet lists them (clockwise from above). */
void landgrid_square(int qx, int qy, int out[2][3][2]);

/* landgrid_square as Bullet's rays split it: along the other diagonal. */
void landgrid_ray_square(int qx, int qy, int out[2][3][2]);

/* The height at (ax, ay) inside square (qx, qy) (0 to 1 across each way),
 * on the triangle the point is in, from the heights at its corners:
 * h00 at (qx, qy), h10 at (qx + 1, qy), h01 at (qx, qy + 1), h11 at
 * (qx + 1, qy + 1). */
float landgrid_height(int qx, int qy, float ax, float ay, float h00, float h10, float h01,
                      float h11);

/* A fan around vertex (cx, cy), x and y both odd: the four squares around
 * it are numbered counterclockwise from (cx, cy) itself: 0 (cx, cy),
 * 1 (cx - 1, cy), 2 (cx - 1, cy - 1), 3 (cx, cy - 1). */
static inline void landgrid_fan_square(int cx, int cy, int k, int *qx, int *qy)
{
    *qx = cx - (k == 1 || k == 2);
    *qy = cy - (k == 2 || k == 3);
}

/* The fans that draw the squares in mask (bit k: square k above) around
 * (cx, cy): each covers a run of squares next to each other going round.
 * Fills first[] and count[] (squares), at most 2 fans; returns how many. */
int landgrid_fans(unsigned mask, int first[2], int count[2]);

/* One fan's vertices, (x, y) each, in GX_TRIANGLEFAN order: the center,
 * then round counterclockwise. 2 x count + 2 of them (at most 10). */
int landgrid_fan_vertices(int cx, int cy, int first, int count, int out[10][2]);

/* The triangles of the squares that reach into the box lo..hi (world units),
 * relative to origin, for walking (physics/sweep.h): heights are the
 * 65 x 65 grid (row by row from the south-west corner) in units of
 * height_unit, and (x0, y0) is that corner in the world. At most max into
 * out; returns how many. In Bullet's order: row by row from the south,
 * west to east, a square's two triangles as landgrid_square gives them
 * (sweep.c keeps the last of two touches at once, as Bullet does). */
int landgrid_collect(const int16_t *heights, float height_unit, float x0, float y0,
                     const float lo[3], const float hi[3], const float origin[3], PhysTri *out,
                     int max);

/* landgrid_collect for a ray: the squares split as landgrid_ray_square. */
int landgrid_collect_ray(const int16_t *heights, float height_unit, float x0, float y0,
                         const float lo[3], const float hi[3], const float origin[3], PhysTri *out,
                         int max);

#endif

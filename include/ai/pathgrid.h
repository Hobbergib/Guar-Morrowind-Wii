/*
 * pathgrid.h - the points and links a cell's actors walk along (the game's
 * PGRD records, in the cell's file: tools/converter/pathgrids.py), and the
 * way from one to another: OpenMW's PathgridGraph (apps/openmw/mwmechanics/
 * pathgrid.cpp), which it uses where it has no navigation mesh.
 *
 * Plain C, tested on a PC (tests/host/test_pathgrid.c, and beside OpenMW's
 * own code in tools/airef). Memory: 26 KB of .bss for the search; the grid
 * stays in the cell's file.
 */
#ifndef GUAR_AI_PATHGRID_H
#define GUAR_AI_PATHGRID_H

#include <stdbool.h>
#include <stdint.h>

#include "physics/sweep.h"

#define PATHGRID_MAX_POINTS 2048 /* the game's largest has 855 */

/* The file's layout (big-endian on the Wii, like it). */
typedef struct GridHeader {
    uint16_t point_count, reserved;
    uint32_t link_count;
} GridHeader;

typedef struct GridPoint {
    int32_t pos[3]; /* the cell's own coordinates: from its corner outside */
    uint16_t first; /* its first link */
    uint16_t part;  /* points of one part can be reached from each other */
    uint8_t links;
    uint8_t reserved[3];
} GridPoint;

typedef struct PathGrid {
    const GridPoint *points;
    const uint16_t *links; /* the points each leads to */
    int count;
    int32_t corner[2]; /* where the cell's corner is in the world */
} PathGrid;

/* Points grid at a grid in a cell's file (4-byte aligned, with size bytes
 * after it), checking its links. False (and none) if it's damaged or has
 * more points than Guar's search can hold. */
bool pathgrid_open(PathGrid *grid, const uint8_t *data, uint32_t size, int32_t corner_x,
                   int32_t corner_y);

/* Where a point is in the world. */
V3 pathgrid_point(const PathGrid *grid, int point);

/* getClosestPoint: the point nearest to a place in the world. */
int pathgrid_closest(const PathGrid *grid, V3 place);

/* getClosestReachablePoint: the nearest one that start leads to; *closest:
 * none that it doesn't lead to is nearer. */
int pathgrid_closest_reachable(const PathGrid *grid, V3 place, int start, bool *closest);

/* aStarSearch: the points from start to goal, both included, the first max
 * of them into path. Returns how many there are (0: no way). */
int pathgrid_search(const PathGrid *grid, int start, int goal, uint16_t *path, int max);

#endif

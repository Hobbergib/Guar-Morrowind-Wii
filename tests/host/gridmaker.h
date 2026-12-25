/* A path grid as the cell files have them, in this PC's byte order, for
 * test_pathgrid.c and test_wander.c: points and which others each leads to. */
#ifndef GUAR_TESTS_GRIDMAKER_H
#define GUAR_TESTS_GRIDMAKER_H

#include <stdint.h>
#include <string.h>

#include "ai/pathgrid.h"

#define GRID_BYTES 4096

/* links: each point's, ended by -1, 8 at most. Returns the size. */
static uint32_t make_grid(uint8_t *out, const int32_t (*points)[3], const uint16_t *parts,
                          int count, const int (*links)[8])
{
    GridHeader *h = (GridHeader *)out;
    GridPoint *p = (GridPoint *)(out + sizeof *h);
    uint16_t *to = (uint16_t *)(p + count);
    *h = (GridHeader){ .point_count = (uint16_t)count };
    for (int i = 0; i < count; i++) {
        memcpy(p[i].pos, points[i], sizeof p[i].pos);
        p[i].first = (uint16_t)h->link_count;
        p[i].part = parts[i];
        p[i].links = 0;
        memset(p[i].reserved, 0, sizeof p[i].reserved);
        for (int k = 0; k < 8 && links[i][k] >= 0; k++) {
            to[h->link_count++] = (uint16_t)links[i][k];
            p[i].links++;
        }
    }
    return (uint32_t)((uint8_t *)(to + h->link_count) - out);
}

#endif

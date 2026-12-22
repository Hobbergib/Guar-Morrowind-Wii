#include "scene/groundray.h"
#include "scene/cell.h"
#include "scene/terrain.h"
#include "world/cellslots.h"

/* The line's box is this much wider than the line, as cell_ray's. */
#define LINE_SLACK 1.0f

int groundray_collect(f32 x, f32 y, f32 top, f32 bottom, const f32 origin[3], PhysTri *out, int max)
{
    f32 lo[3] = { x - LINE_SLACK, y - LINE_SLACK, bottom - LINE_SLACK };
    f32 hi[3] = { x + LINE_SLACK, y + LINE_SLACK, top + LINE_SLACK };
    int n = 0;
    for (int i = 0; i < cellslots_count() && n < max; i++) {
        const CellSlot *s = cellslots_slot(i);
        if (s->state != SLOT_SHOWN)
            continue;
        if (s->terrain_ok)
            n += terrain_collect_ray(&s->terrain, lo, hi, origin, out + n, max - n);
        if (s->cell_ok)
            n += cell_collect_collision(&s->cell, lo, hi, origin, out + n, max - n);
    }
    return n < max ? n : -1; /* full: the floor may be one left out */
}

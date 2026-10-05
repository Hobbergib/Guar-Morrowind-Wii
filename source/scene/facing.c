#include <math.h>

#include "physics/sweep.h"
#include "scene/facing.h"
#include "scene/terrain.h"

#define LAND_TRIS 512

static PhysTri s_land[LAND_TRIS];

/* How far along the line the land is, within max (relative to eye). */
static f32 land_distance(const CellSlot *s, const f32 eye[3], const f32 dir[3], f32 max)
{
    f32 lo[3], hi[3];
    for (int k = 0; k < 3; k++) {
        f32 end = eye[k] + dir[k] * max;
        lo[k] = fminf(eye[k], end) - 1.0f;
        hi[k] = fmaxf(eye[k], end) + 1.0f;
    }
    int n = terrain_collect_collision(&s->terrain, lo, hi, eye, s_land, LAND_TRIS);
    V3 ray = { dir[0], dir[1], dir[2] };
    f32 best = max;
    for (int i = 0; i < n; i++) {
        f32 d;
        if (ray_hits_triangle(ray, &s_land[i], &d) && d < best)
            best = d;
    }
    return best;
}

bool facing_find(const guVector *eye, const guVector *dir, f32 max, Faced *out)
{
    f32 from[3] = { eye->x, eye->y, eye->z }, along[3] = { dir->x, dir->y, dir->z };
    f32 best = max;
    bool found = false;
    for (int i = 0; i < cellslots_count(); i++) {
        CellSlot *s = cellslots_slot(i);
        if (s->state != SLOT_SHOWN)
            continue;
        if (s->terrain_ok) {
            f32 land = land_distance(s, from, along, best);
            if (land < best) {
                best = land;
                found = false; /* the land is in the way */
            }
        }
        f32 d;
        u32 ref;
        if (s->cell_ok && cell_ray(&s->cell, from, along, best, &d, &ref)) {
            best = d;
            out->slot = s;
            out->ref = ref;
            out->distance = d;
            found = true;
        }
    }
    return found;
}

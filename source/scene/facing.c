#include <math.h>

#include "physics/ray.h"
#include "scene/actors.h"
#include "scene/facing.h"
#include "scene/terrain.h"

#define LAND_TRIS 512
/* A door this far behind what the line hits first still counts as faced. */
#define DOOR_RECESS 32.0f

static PhysTri s_land[LAND_TRIS];

/* How far along the line the land is, within max (relative to eye): the land
 * as it's drawn, as OpenMW finds what's faced against its drawn scene
 * (RenderingManager::castCameraToViewportRay), not with a Bullet ray. */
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
    /* The nearest thing the line meets (land or object), and the nearest door. */
    f32 block = max, door = max;
    Faced nearest = { 0 }, nearest_door = { 0 };
    bool any = false, any_door = false;
    for (int i = 0; i < cellslots_count(); i++) {
        CellSlot *s = cellslots_slot(i);
        if (s->state != SLOT_SHOWN)
            continue;
        if (s->terrain_ok) {
            f32 land = land_distance(s, from, along, block);
            if (land < block) {
                block = land;
                any = false; /* the land is in the way */
            }
        }
        if (!s->cell_ok)
            continue;
        CellRayHits hits;
        cell_ray(&s->cell, from, along, max, &hits);
        if (hits.hit && hits.distance < block) {
            block = hits.distance;
            nearest = (Faced){ s, hits.ref, hits.distance };
            any = true;
        }
        if (hits.door_hit && hits.door_distance < door) {
            door = hits.door_distance;
            nearest_door = (Faced){ s, hits.door_ref, hits.door_distance };
            any_door = true;
        }
    }
    ActorHit who;
    const bool behind = any_door && door <= block + DOOR_RECESS;
    if (actors_ray(from, along, behind ? door : block, &who)) {
        *out = (Faced){ who.slot, who.ref, who.distance };
        return true;
    }
    /* A door set back in its frame: the frame's collision often spans the
     * doorway in front of it, where OpenMW's rendered frame has a hole. */
    if (behind) {
        *out = nearest_door;
        return true;
    }
    if (any)
        *out = nearest;
    return any;
}

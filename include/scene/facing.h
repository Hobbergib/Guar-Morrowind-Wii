/*
 * facing.h - what the player looks at, for using it (OpenMW's
 * World::getFacedObject): the nearest placed object or land that a line
 * from the eye along the view hits, within reach (OpenMW's activation
 * distance, iMaxActivateDist: 192 units). Collision triangles stand in for
 * the rendered ones OpenMW tests, so objects without collision (items)
 * can't be faced yet; doors, containers and the like can. A door counts
 * even 32 units behind what the line hits first: door frames' collision
 * often spans the doorway in front of the door (the lighthouse's in Seyda
 * Neen), where the rendered frame OpenMW tests has a hole.
 *
 * Memory: up to 512 land triangles at a time, .bss (18 KB).
 */
#ifndef GUAR_SCENE_FACING_H
#define GUAR_SCENE_FACING_H

#include <gccore.h>

#include "world/cellslots.h"

#define FACING_REACH 192.0f /* iMaxActivateDist */

typedef struct Faced {
    CellSlot *slot; /* the cell the object is in */
    u32 ref;        /* the object: an index into its cell's placed objects */
    f32 distance;
} Faced;

/* The placed object, or someone, the line from eye along dir (a unit vector)
 * hits first within max units, unless the land is nearer. False if none.
 * People and creatures are met by their boxes: OpenMW looks for their drawn
 * bodies, which are thinner. */
bool facing_find(const guVector *eye, const guVector *dir, f32 max, Faced *out);

#endif

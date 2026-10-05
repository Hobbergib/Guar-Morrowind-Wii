/*
 * sweep.h - moving an ellipsoid through triangles: it stops at what it
 * touches and slides along it ("collide and slide", after Kasper Fauerby's
 * "Improved Collision detection and Response", 2003).
 *
 * The ellipsoid is the player's body. Space is scaled by its radii so that it
 * becomes a sphere of radius 1 ("ellipsoid space"), and a moving sphere
 * against a triangle has an exact answer: the first touch of the plane
 * inside the triangle, else of a corner or an edge. Triangles count from
 * both sides, as Bullet's triangle meshes do in OpenMW, except that one the
 * sphere is moving away from (or along) never stops it, so the body can't
 * get stuck in what it already touches.
 *
 * Positions are relative to an origin near the body (the caller's), so
 * floats keep their precision far from the world's origin.
 *
 * Plain C with no libogc dependency, so it's tested on a PC.
 */
#ifndef GUAR_PHYSICS_SWEEP_H
#define GUAR_PHYSICS_SWEEP_H

#include <stdbool.h>

typedef struct V3 {
    float x, y, z;
} V3;

/* A triangle, in world units relative to the caller's origin. */
typedef struct PhysTri {
    V3 v[3];
} PhysTri;

typedef struct SweepBody {
    V3 radii; /* the ellipsoid's half sizes (x, y horizontal, z up) */
} SweepBody;

/* What a move ran into last (when it ran into something). */
typedef struct SweepContact {
    bool hit;
    V3 normal; /* the slide's: world space, unit length, toward the body */
    V3 face;   /* the triangle's, turned toward the body (when two touch at
                * once, as at an edge, the one facing most upward) */
    V3 point;  /* where the body touched it (relative to the same origin) */
} SweepContact;

/* Moves the body's center from *center by move (world units), stopping at
 * triangles and sliding along them, a few times at most. A contact whose
 * slide normal points up less than min_up (its world z; -2 for none)
 * slides as on a vertical wall, so walking can't ride up what's too steep
 * to stand on. Writes the end position back, and the last surface touched
 * to contact (may be NULL). Returns how far the center actually moved. */
float sweep_move(const SweepBody *body, V3 *center, V3 move, float min_up, const PhysTri *tris,
                 int count, SweepContact *contact);

/* Whether the body could go straight from center along move without
 * touching anything: the fraction of move it gets before the first touch
 * (1 if none), with the surface it would touch. */
float sweep_cast(const SweepBody *body, V3 center, V3 move, const PhysTri *tris, int count,
                 SweepContact *contact);

#endif

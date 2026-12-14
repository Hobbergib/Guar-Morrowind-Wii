/*
 * sweep.h - moving a box through triangles: how far it gets before it
 * touches one, and what it touched. This is the one test OpenMW's movement
 * code is built on (its ActorTracer: Bullet's convex sweep of the actor's
 * box, apps/openmw/mwphysics/trace.cpp), so physics/mover.c can follow
 * OpenMW's MovementSolver step by step.
 *
 * The box is axis aligned, as OpenMW's actors are by default ("actor
 * collision shape type = 0"). A moving box against a triangle has an exact
 * answer by the separating axis test: the box and the triangle overlap only
 * if they overlap along all of 13 axes (the box's three, the triangle's
 * normal, and each box axis crossed with each triangle edge), so the touch
 * is when the last of those starts overlapping. Triangles count from both
 * sides, as Bullet's triangle meshes do in OpenMW; one the box is moving
 * away from or along never stops it (OpenMW's ActorConvexCallback), so it
 * can't get stuck in what it already touches.
 *
 * Positions are relative to an origin near the box (the caller's), so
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

/* What a trace found (OpenMW's ActorTracer). */
typedef struct Trace {
    bool hit;
    float fraction; /* of the way the box got before touching: 1 if nothing */
    V3 end;         /* the box's center there */
    V3 normal;      /* the touched surface's, toward the box (up if nothing) */
    V3 point;       /* where it touched: the lowest point of the touch */
    bool actor;     /* what it touched is another actor's box (physics/actorsweep.h) */
} Trace;

/* Moves a box (half sizes half) from center start toward end. */
void sweep_box(V3 half, V3 start, V3 end, const PhysTri *tris, int count, Trace *out);

/* Whether the line from the origin along dir crosses triangle t (from
 * either side), and how far along it, in lengths of dir (Moller and
 * Trumbore's test). For what the player faces. */
bool ray_hits_triangle(V3 dir, const PhysTri *t, float *distance);

/* How deep a box (half sizes half) at the origin is into triangle t, by the
 * same separating axes: the least distance it would have to move to come
 * out, 0 if they're apart.
 * For telling whether a swinging door pushes further into the player. */
float box_triangle_depth(V3 half, const PhysTri *t);

/* What OpenMW's unstuck learns from Bullet's contact test of the actor's
 * box (MovementSolver.cpp's ContactCollectionCallback): of the triangles
 * the box overlaps, each with the least move that frees it (Bullet's
 * penetration depth; here by the same separating axes), leaving out those
 * it moves the same way as. Bullet also reports triangles within about
 * 0.02 of touching; those aren't here. */
typedef struct BoxContacts {
    float distance; /* the deepest overlap, as a negative distance; 0 if none */
    V3 normal;      /* its way out */
    V3 sum;         /* every overlap's way out times its depth, added */
    V3 max;         /* the largest of those along each axis (sizes) */
} BoxContacts;

/* The box (half sizes half) at center, moving at velocity. */
void box_contacts(V3 half, V3 center, V3 velocity, const PhysTri *tris, int count,
                  BoxContacts *out);

/* Whether the line from the origin along dir (a unit vector) meets the
 * sphere at center, and where it goes in (*distance). From inside the
 * sphere it counts only when it points within half the radius of the
 * middle, at distance 0, so a sphere round the eye isn't met whichever way
 * it looks. */
bool ray_hits_sphere(V3 dir, V3 center, float radius, float *distance);

#endif

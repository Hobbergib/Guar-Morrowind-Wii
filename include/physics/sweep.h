/*
 * sweep.h - moving a box through triangles: how far it gets before it
 * touches one, and what it touched. This is the one test OpenMW's movement
 * code is built on (its ActorTracer: Bullet's convex sweep of the actor's
 * box, apps/openmw/mwphysics/trace.cpp), so physics/mover.c can follow
 * OpenMW's MovementSolver step by step.
 *
 * Bullet's own code decides each triangle (physics/bulletcast.h), as its
 * rounding decides what a corner or a ledge does. Here an exact test goes
 * first, the box being axis aligned (as OpenMW's actors are by default,
 * "actor collision shape type = 0"): a moving box and a triangle can meet
 * only if they overlap along all of 13 axes at once (the box's three, the
 * triangle's normal, and each box axis crossed with each triangle edge).
 * With the box a little bigger, that leaves out every triangle Bullet
 * wouldn't hit before the nearest so far, and hardly any other: one or
 * two a sweep are left for Bullet.
 *
 * Triangles count from both sides, as Bullet's triangle meshes do in OpenMW;
 * one the box is moving away from or along never stops it (OpenMW's
 * ActorConvexCallback), so it can't get stuck in what it already touches.
 *
 * Positions are the world's, floats, as OpenMW keeps them (how they round
 * far from the middle of the world is part of how it moves). Triangles are
 * relative to an origin near the body, so theirs keep their precision.
 *
 * C with no libogc dependency, so it's tested on a PC.
 */
#ifndef GUAR_PHYSICS_SWEEP_H
#define GUAR_PHYSICS_SWEEP_H

#include <stdbool.h>

typedef struct V3 {
    float x, y, z;
} V3;

/* A triangle, in world units relative to an origin given with it. */
typedef struct PhysTri {
    V3 v[3];
} PhysTri;

/* Where one of OpenMW's collision shapes has its middle, for the triangles
 * before number end (and from the shape before's end): Bullet measures a
 * shape's corners from there, and how that rounds settles ties. A cell's land
 * is one: the cell's middle, halfway between its lowest and highest. */
typedef struct PhysShape {
    int end;
    V3 center; /* in the world */
} PhysShape;

/* Triangles near a body, relative to origin (in the world). */
typedef struct PhysTris {
    const PhysTri *list;
    int count;
    V3 origin;
    const PhysShape *shapes; /* past the last one's end, the world's middle */
    int shape_count;
} PhysTris;

/* What a trace found (OpenMW's ActorTracer). */
typedef struct Trace {
    bool hit;
    float fraction; /* of the way the box got before touching: 1 if nothing */
    V3 end;         /* the box's center there */
    V3 normal;      /* the touched surface's, toward the box (up if nothing) */
    V3 point;       /* where on it they touched */
    bool actor;     /* what it touched is another actor's box (physics/actorsweep.h) */
} Trace;

/* Moves a box (half sizes half) from center start toward end:
 * ActorTracer::doTrace. short_first: as it
 * does for an actor on the ground, the first 2.1 units are tried on their
 * own, and a hit there is taken, before the whole way is. */
void sweep_box(V3 half, V3 start, V3 end, bool short_first, const PhysTris *tris, Trace *out);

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
 * box (MovementSolver.cpp's ContactCollectionCallback): the triangles the
 * box overlaps or nearly touches (bullet_touch), each with how deep it is
 * and the way out, leaving out those it moves the same way as. In doubles,
 * as there. */
typedef struct BoxContacts {
    double distance; /* the deepest overlap, as a negative distance; 0 if none */
    double sum[3];   /* every contact's way out times its depth, added */
    double max[3];   /* the largest of those along each axis (sizes) */
} BoxContacts;

/* The box (half sizes half) at center, moving at velocity. */
void box_contacts(V3 half, V3 center, V3 velocity, const PhysTris *tris, BoxContacts *out);

/* Whether the line from the origin along dir (a unit vector) meets the
 * sphere at center, and where it goes in (*distance). From inside the
 * sphere it counts only when it points within half the radius of the
 * middle, at distance 0, so a sphere round the eye isn't met whichever way
 * it looks. */
bool ray_hits_sphere(V3 dir, V3 center, float radius, float *distance);

#endif

/* Bullet's box against a triangle (physics/bulletcast.h). Bullet's files are
 * compiled here, unchanged, inside a namespace, so that tools/physref and
 * tests/host can have the PC's own Bullet beside them. */
#include <assert.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "physics/bulletcast.h"

#ifndef BT_USE_DOUBLE_PRECISION
#define BT_USE_DOUBLE_PRECISION /* as OpenMW's Bullet */
#endif

namespace guar_bullet
{
#include "BulletCollision/NarrowPhaseCollision/btConvexCast.cpp"
#include "BulletCollision/NarrowPhaseCollision/btContinuousConvexCollision.cpp"
#include "BulletCollision/NarrowPhaseCollision/btVoronoiSimplexSolver.cpp"
#include "BulletCollision/NarrowPhaseCollision/btGjkPairDetector.cpp"
#include "BulletCollision/NarrowPhaseCollision/btGjkEpaPenetrationDepthSolver.cpp"
#include "BulletCollision/NarrowPhaseCollision/btGjkEpa2.cpp"
}

using namespace guar_bullet;

/* MWPhysics::Actor's margin on its box, a float there. */
static const btScalar k_margin = 0.001f;
static const btScalar k_breaking = 0.02; /* gContactBreakingThreshold */

static btVector3 vector(const double p[3])
{
    return btVector3(p[0], p[1], p[2]);
}

static btTransform placed(const double p[3])
{
    btTransform t;
    t.setOrigin(btVector3(p[0], p[1], p[2]));
    return t;
}

static void copy(const btVector3 &v, double out[3])
{
    out[0] = v.x();
    out[1] = v.y();
    out[2] = v.z();
}

/* btTriangleConvexcastCallback::processTriangle */
extern "C" bool bullet_cast(V3 half, const double from[3], const double to[3],
                            const double center[3], const double tri[3][3], BulletHit *out)
{
    const btConvexShape box(btVector3(half.x, half.y, half.z), k_margin);
    const btConvexShape triangle(vector(tri[0]), vector(tri[1]), vector(tri[2]));
    const btTransform still = placed(center);
    btVoronoiSimplexSolver simplex;
    btGjkEpaPenetrationDepthSolver depth;
    btContinuousConvexCollision caster(&box, &triangle, &simplex, &depth);
    btConvexCast::CastResult result;
    result.m_fraction = btScalar(1.);
    result.m_allowedPenetration = 0;
    if (!caster.calcTimeOfImpact(placed(from), placed(to), still, still, result) ||
        result.m_normal.length2() <= btScalar(0.0001) || !(result.m_fraction < btScalar(1.)))
        return false;
    result.m_normal.normalize();
    out->fraction = result.m_fraction;
    copy(result.m_normal, out->normal);
    copy(result.m_hitPoint, out->point);
    return true;
}

/* Bullet's answer where a sweep starts (btContinuousConvexCollision::
 * computeClosestPoints), and what was asked. */
struct Start
{
    double from[3], center[3], tri[3][3];
    V3 half;
    bool found;
    btScalar distance;
    btVector3 normal, point;
};

#define STARTS 128 /* a power of two */
static Start s_starts[STARTS];

static bool same(const Start &s, V3 half, const double from[3], const double center[3],
                 const double tri[3][3])
{
    return memcmp(s.from, from, sizeof s.from) == 0 && memcmp(s.tri, tri, sizeof s.tri) == 0 &&
           memcmp(s.center, center, sizeof s.center) == 0 &&
           memcmp(&s.half, &half, sizeof half) == 0;
}

static const Start &start_of(V3 half, const double from[3], const double center[3],
                             const double tri[3][3])
{
    unsigned hash = 0, words[8];
    memcpy(words, from, 6 * sizeof(unsigned));
    memcpy(words + 6, &tri[0][0], sizeof(unsigned));
    memcpy(words + 7, &tri[1][1], sizeof(unsigned));
    for (unsigned w : words)
        hash = (hash ^ w) * 0x9E3779B1u;
    for (int k = 1; k < 3; k++) { /* the triangles of a square of land share corners */
        memcpy(words, tri[k], 2 * sizeof(unsigned));
        hash = (hash ^ words[0] ^ words[1]) * 0x9E3779B1u;
    }
    Start &s = s_starts[(hash >> 20) & (STARTS - 1)];
    if (same(s, half, from, center, tri))
        return s;
    memcpy(s.from, from, sizeof s.from);
    memcpy(s.center, center, sizeof s.center);
    memcpy(s.tri, tri, sizeof s.tri);
    s.half = half;
    const btConvexShape box(btVector3(half.x, half.y, half.z), k_margin);
    const btConvexShape triangle(vector(tri[0]), vector(tri[1]), vector(tri[2]));
    btVoronoiSimplexSolver simplex;
    btGjkEpaPenetrationDepthSolver depth;
    btGjkPairDetector gjk(&box, &triangle, box.getShapeType(), triangle.getShapeType(),
                          box.getMargin(), triangle.getMargin(), &simplex, &depth);
    btGjkPairDetector::ClosestPointInput input;
    input.m_transformA = placed(from);
    input.m_transformB = placed(center);
    btPointCollector nearest;
    gjk.getClosestPoints(input, nearest, 0);
    s.found = nearest.m_hasResult;
    s.distance = nearest.m_distance;
    s.normal = nearest.m_normalOnBInWorld;
    s.point = nearest.m_pointInWorld;
    return s;
}

/* btContinuousConvexCollision::calcTimeOfImpact, for a box and a triangle
 * that don't turn, as far as the first answer decides it. */
extern "C" bool bullet_cast_touching(V3 half, const double from[3], const double to[3],
                                     const double center[3], const double tri[3][3], BulletHit *out)
{
    const Start &s = start_of(half, from, center, tri);
    if (!s.found)
        return false;
    const btTransform still = placed(center);
    btVector3 way, other, turn;
    btTransformUtil::calculateVelocity(placed(from), placed(to), btScalar(1.), way, turn);
    btTransformUtil::calculateVelocity(still, still, btScalar(1.), other, turn);
    const btVector3 closing = other - way;
    if (closing.length() == btScalar(0.) || closing.dot(s.normal) <= SIMD_EPSILON)
        return false;
    if (s.distance > btScalar(0.001f)) /* near, and coming nearer */
        return bullet_cast(half, from, to, center, tri, out);
    btVector3 normal = s.normal;
    if (normal.length2() <= btScalar(0.0001))
        return false;
    normal.normalize();
    out->fraction = 0.0;
    copy(normal, out->normal);
    copy(s.point, out->point);
    return true;
}

/* Whether the triangle is all to one side of the box, further than
 * threshold: btConvexTriangleCallback::processTriangle's early way out. */
static bool aside(const btConvexShape &box, const btVector3 &at, const btVector3 &normal,
                  const btVector3 &corner, btScalar threshold)
{
    btVector3 nearest = at + box.localGetSupportingVertex(normal);
    return normal.dot(corner) - normal.dot(nearest) > threshold;
}

/* btConvexTriangleCallback::processTriangle, then btConvexConvexAlgorithm's
 * one pair of closest points. */
extern "C" bool bullet_touch(V3 half, const double at[3], const double center[3],
                             const double tri[3][3], double *distance, double normal[3])
{
    const btConvexShape box(btVector3(half.x, half.y, half.z), k_margin);
    const btTransform here = placed(at), shape = placed(center);
    const btVector3 reach = box.halfWithMargin(), from = shape.inverse() * here.getOrigin();
    const btVector3 lo = from - reach, hi = from + reach;
    for (int k = 0; k < 3; k++) /* TestTriangleAgainstAabb2 */
        if (fmin(tri[0][k], fmin(tri[1][k], tri[2][k])) > hi[k] ||
            fmax(tri[0][k], fmax(tri[1][k], tri[2][k])) < lo[k])
            return false;
    const btConvexShape triangle(vector(tri[0]), vector(tri[1]), vector(tri[2]));

    /* btCollisionShape::getContactBreakingThreshold: of the box's size (the
     * world's shapes are bigger, and Bullet takes the lesser). */
    const btScalar threshold = (reach + reach).length() * btScalar(0.5) * k_breaking;
    const btVector3 a = shape(vector(tri[0])), b = shape(vector(tri[1])), c = shape(vector(tri[2]));
    btVector3 face = (b - a).cross(c - a);
    face.normalize();
    if (aside(box, here.getOrigin(), face, a, threshold))
        return false;
    face *= -1;
    if (aside(box, here.getOrigin(), face, a, threshold))
        return false;

    btVoronoiSimplexSolver simplex;
    btGjkEpaPenetrationDepthSolver depth;
    btGjkPairDetector detector(&box, &triangle, &simplex, &depth);
    btGjkPairDetector::ClosestPointInput input;
    input.m_maximumDistanceSquared = box.getMargin() + triangle.getMargin() + threshold;
    input.m_maximumDistanceSquared *= input.m_maximumDistanceSquared;
    input.m_transformA = here;
    input.m_transformB = shape;
    btPointCollector found;
    detector.getClosestPoints(input, found, 0);
    if (!found.m_hasResult)
        return false;
    *distance = found.m_distance;
    copy(found.m_normalOnBInWorld, normal);
    return true;
}

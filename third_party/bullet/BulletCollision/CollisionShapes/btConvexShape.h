/* Guar's stand-in for Bullet's CollisionShapes/btConvexShape.h (README.md):
 * a box or a triangle, answering as Bullet's btBoxShape, btTriangleShape and
 * btConvexShape do. */
#ifndef BT_CONVEX_SHAPE_INTERFACE1
#define BT_CONVEX_SHAPE_INTERFACE1

#include "LinearMath/btTransform.h"
#include "LinearMath/btVector3.h"
#include "btCollisionMargin.h"

class btConvexShape
{
    /* The box's half sizes less its margin, or the triangle's corners. */
    btVector3 m_points[3];
    btScalar m_margin;
    bool m_box;

  public:
    /* btBoxShape(half), then setMargin(margin): the margin comes out of the
     * sizes as Bullet takes it out, in the same steps. */
    btConvexShape(const btVector3 &half, btScalar margin)
        : m_margin(CONVEX_DISTANCE_MARGIN), m_box(true)
    {
        m_points[0] = half - btVector3(m_margin, m_margin, m_margin);
        btScalar safe = 0.1f * half[half.minAxis()];
        if (safe < m_margin)
            setMargin(safe);
        setMargin(margin);
    }

    /* btTriangleShape(a, b, c) with no margin. */
    btConvexShape(const btVector3 &a, const btVector3 &b, const btVector3 &c)
        : m_margin(0), m_box(false)
    {
        m_points[0] = a;
        m_points[1] = b;
        m_points[2] = c;
    }

    /* btBoxShape::setMargin */
    void setMargin(btScalar margin)
    {
        btVector3 whole = m_points[0] + btVector3(m_margin, m_margin, m_margin);
        m_margin = margin;
        m_points[0] = whole - btVector3(margin, margin, margin);
    }

    /* The box's half sizes, with the margin back on (btBoxShape's corners
     * and its getAabb). */
    btVector3 halfWithMargin() const
    {
        return m_points[0] + btVector3(m_margin, m_margin, m_margin);
    }

    /* btBoxShape::localGetSupportingVertex: a corner, the margin and all. */
    btVector3 localGetSupportingVertex(const btVector3 &dir) const
    {
        btVector3 half = halfWithMargin();
        return btVector3(btFsels(dir.x(), half.x(), -half.x()),
                         btFsels(dir.y(), half.y(), -half.y()),
                         btFsels(dir.z(), half.z(), -half.z()));
    }

    int getShapeType() const
    {
        return m_box ? 0 : 1;
    }
    bool isConvex2d() const
    {
        return false;
    }
    btScalar getMargin() const
    {
        return m_margin;
    }
    btScalar getMarginNonVirtual() const
    {
        return m_margin;
    }
    /* Only multiplied by how fast it turns: not at all. */
    btScalar getAngularMotionDisc() const
    {
        return 0;
    }

    btVector3 localGetSupportVertexWithoutMarginNonVirtual(const btVector3 &dir) const
    {
        if (m_box)
            return btVector3(btFsels(dir.x(), m_points[0].x(), -m_points[0].x()),
                             btFsels(dir.y(), m_points[0].y(), -m_points[0].y()),
                             btFsels(dir.z(), m_points[0].z(), -m_points[0].z()));
        btVector3 dots = dir.dot3(m_points[0], m_points[1], m_points[2]);
        return m_points[dots.maxAxis()];
    }

    btVector3 localGetSupportVertexNonVirtual(const btVector3 &dir) const
    {
        btVector3 unit = dir;
        if (unit.length2() < (SIMD_EPSILON * SIMD_EPSILON))
            unit.setValue(btScalar(-1.), btScalar(-1.), btScalar(-1.));
        unit.normalize();
        return localGetSupportVertexWithoutMarginNonVirtual(unit) + m_margin * unit;
    }
};

#endif

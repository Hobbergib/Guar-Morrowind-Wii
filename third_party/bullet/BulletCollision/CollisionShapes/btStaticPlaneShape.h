/* Guar's stand-in for Bullet's btStaticPlaneShape.h (README.md): named by
 * btContinuousConvexCollision's planes, which Guar never sweeps against. */
#ifndef BT_STATIC_PLANE_SHAPE_H
#define BT_STATIC_PLANE_SHAPE_H

#include "btConvexShape.h"

class btStaticPlaneShape
{
    btVector3 m_normal;

  public:
    const btVector3 &getPlaneNormal() const
    {
        return m_normal;
    }
    btScalar getPlaneConstant() const
    {
        return 0;
    }
};

#endif

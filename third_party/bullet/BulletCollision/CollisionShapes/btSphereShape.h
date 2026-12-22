/* Guar's stand-in for Bullet's btSphereShape.h (README.md): named by
 * btGjkEpaSolver2::SignedDistance, which Guar never calls. */
#ifndef BT_SPHERE_MINKOWSKI_H
#define BT_SPHERE_MINKOWSKI_H

#include "btConvexShape.h"

class btSphereShape : public btConvexShape
{
  public:
    btSphereShape(btScalar radius) : btConvexShape(btVector3(0, 0, 0), radius)
    {
    }
};

#endif

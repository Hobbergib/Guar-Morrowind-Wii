/* Guar's stand-in for Bullet's LinearMath/btTransformUtil.h (README.md):
 * moving without turning. */
#ifndef BT_TRANSFORM_UTIL_H
#define BT_TRANSFORM_UTIL_H

#include "btTransform.h"

class btTransformUtil
{
  public:
    static void integrateTransform(const btTransform &from, const btVector3 &linvel,
                                   const btVector3 &, btScalar timeStep, btTransform &out)
    {
        out.setOrigin(from.getOrigin() + linvel * timeStep);
    }

    static void calculateVelocity(const btTransform &from, const btTransform &to, btScalar timeStep,
                                  btVector3 &linVel, btVector3 &angVel)
    {
        linVel = (to.getOrigin() - from.getOrigin()) / timeStep;
        angVel.setValue(0, 0, 0);
    }
};

#endif

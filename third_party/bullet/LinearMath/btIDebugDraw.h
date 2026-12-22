/* Guar's stand-in for Bullet's LinearMath/btIDebugDraw.h (README.md): none
 * is ever given, so nothing is drawn. */
#ifndef BT_IDEBUG_DRAW__H
#define BT_IDEBUG_DRAW__H

#include "btTransform.h"
#include "btVector3.h"

class btIDebugDraw
{
  public:
    void drawSphere(const btVector3 &, btScalar, const btVector3 &)
    {
    }
};

#endif

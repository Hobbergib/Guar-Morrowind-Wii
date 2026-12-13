/* Guar's stand-in for OpenMW's mwphysics/projectile.hpp: no projectiles fly
 * in the comparisons; the movement code only needs the type. */
#ifndef OPENMW_MWPHYSICS_PROJECTILE_H
#define OPENMW_MWPHYSICS_PROJECTILE_H

#include <LinearMath/btVector3.h>

#include "ptrholder.hpp"

class btCollisionObject;

namespace MWPhysics
{
    class Projectile : public PtrHolder
    {
    public:
        bool isActive() const { return false; }
        bool isValidTarget(const btCollisionObject*) const { return false; }
        void hit(const btCollisionObject*, btVector3, btVector3) {}
    };
}

#endif

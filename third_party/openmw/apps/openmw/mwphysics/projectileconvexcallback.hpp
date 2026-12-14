/* Guar's stand-in for OpenMW's mwphysics/projectileconvexcallback.hpp:
 * projectiles aren't compared, so a plain closest-hit sweep. */
#ifndef OPENMW_MWPHYSICS_PROJECTILECONVEXCALLBACK_H
#define OPENMW_MWPHYSICS_PROJECTILECONVEXCALLBACK_H

#include <BulletCollision/CollisionDispatch/btCollisionWorld.h>

namespace MWPhysics
{
    class Projectile;

    class ProjectileConvexCallback : public btCollisionWorld::ClosestConvexResultCallback
    {
    public:
        ProjectileConvexCallback(const btCollisionObject*, const btCollisionObject*, const btVector3& from,
            const btVector3& to, Projectile&)
            : ClosestConvexResultCallback(from, to)
        {
        }
    };
}

#endif

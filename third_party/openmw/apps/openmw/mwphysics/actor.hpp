/* Guar's stand-in for OpenMW's mwphysics/actor.hpp: what
 * MovementSolver::traceDown asks of an actor (its collision object, where
 * it is, and being told whether it stands), and the MWWorld::Ptr it takes. */
#ifndef OPENMW_MWPHYSICS_ACTOR_H
#define OPENMW_MWPHYSICS_ACTOR_H

#include <osg/Vec3f>

class btCollisionObject;

namespace MWWorld
{
    class Ptr
    {
    public:
        struct Position
        {
            osg::Vec3f mPos;
            osg::Vec3f asVec3() const { return mPos; }
        };
        struct RefData
        {
            Position mPosition;
            const Position& getPosition() const { return mPosition; }
        };
        RefData mRefData;
        const RefData& getRefData() const { return mRefData; }
    };
}

namespace MWPhysics
{
    class Actor
    {
    public:
        btCollisionObject* mCollisionObject = nullptr;
        osg::Vec3f mCollisionObjectPosition;
        bool mOnGround = false;
        bool mOnSlope = false;

        const btCollisionObject* getCollisionObject() const { return mCollisionObject; }
        osg::Vec3f getCollisionObjectPosition() const { return mCollisionObjectPosition; }
        void setOnGround(bool grounded) { mOnGround = grounded; }
        void setOnSlope(bool slope) { mOnSlope = slope; }
    };
}

#endif

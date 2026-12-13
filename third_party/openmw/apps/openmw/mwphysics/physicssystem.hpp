/* Guar's stand-in for OpenMW's mwphysics/physicssystem.hpp: the frame data
 * the movement code reads and writes, with OpenMW's fields (not const here,
 * so a test can fill them in; nothing else differs). */
#ifndef OPENMW_MWPHYSICS_PHYSICSSYSTEM_H
#define OPENMW_MWPHYSICS_PHYSICSSYSTEM_H

#include <osg/Vec2f>
#include <osg/Vec3f>

#include "object.hpp"

class btCollisionObject;

namespace MWPhysics
{
    class Projectile;

    struct ActorFrameData
    {
        osg::Vec3f mPosition;
        osg::Vec3f mInertia;
        const btCollisionObject* mStandingOn = nullptr;
        bool mIsOnGround = false;
        bool mIsOnSlope = false;
        bool mWalkingOnWater = false;
        bool mInert = false;
        btCollisionObject* mCollisionObject = nullptr;
        float mSwimLevel = 0.f;
        float mSlowFall = 1.f;
        osg::Vec2f mRotation;
        osg::Vec3f mMovement;
        osg::Vec3f mLastStuckPosition;
        float mWaterlevel = 0.f;
        float mHalfExtentsZ = 0.f;
        float mOldHeight = 0.f;
        unsigned int mStuckFrames = 0;
        bool mFlying = false;
        bool mWasOnGround = false;
        bool mIsAquatic = false;
        bool mWaterCollision = false;
        bool mSkipCollisionDetection = false;
        bool mIsPlayer = true;
    };

    struct ProjectileFrameData
    {
        osg::Vec3f mPosition;
        osg::Vec3f mMovement;
        const btCollisionObject* mCaster = nullptr;
        const btCollisionObject* mCollisionObject = nullptr;
        Projectile* mProjectile = nullptr;
    };

    struct WorldFrameData
    {
        bool mIsInStorm = false;
        osg::Vec3f mStormDirection;
    };
}

#endif

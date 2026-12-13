/* Guar's stand-in for OpenMW's mwphysics/object.hpp: a static object, which
 * the movement code tells it was bumped into (scripts' collision checks;
 * nothing here). */
#ifndef OPENMW_MWPHYSICS_OBJECT_H
#define OPENMW_MWPHYSICS_OBJECT_H

#include "ptrholder.hpp"

namespace MWPhysics
{
    enum ScriptedCollisionType : char
    {
        ScriptedCollisionType_None = 0,
        ScriptedCollisionType_Actor = 1,
        // Note that this isn't 3, colliding with a player doesn't count as colliding with an actor
        ScriptedCollisionType_Player = 2
    };

    class Object : public PtrHolder
    {
    public:
        void addCollision(ScriptedCollisionType) {}
    };
}

#endif

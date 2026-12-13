/* Guar's stand-in for OpenMW's mwphysics/ptrholder.hpp: what a collision
 * object's user pointer is (the movement code only casts it). */
#ifndef OPENMW_MWPHYSICS_PTRHOLDER_H
#define OPENMW_MWPHYSICS_PTRHOLDER_H

namespace MWPhysics
{
    class PtrHolder
    {
    public:
        virtual ~PtrHolder() = default;
    };
}

#endif

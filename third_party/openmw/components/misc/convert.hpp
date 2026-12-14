/* Guar's stand-in for OpenMW's components/misc/convert.hpp: only the two
 * conversions mwphysics' movement code uses, as OpenMW writes them. */
#ifndef OPENMW_COMPONENTS_MISC_CONVERT_H
#define OPENMW_COMPONENTS_MISC_CONVERT_H

#include <LinearMath/btVector3.h>
#include <osg/Quat> /* the real one includes it, and movementsolver.cpp relies on that */
#include <osg/Vec3f>

namespace Misc::Convert
{
    inline btVector3 toBullet(const osg::Vec3f& vec)
    {
        return btVector3(vec.x(), vec.y(), vec.z());
    }

    inline osg::Vec3f toOsg(const btVector3& vec)
    {
        return osg::Vec3f(vec.x(), vec.y(), vec.z());
    }
}

#endif

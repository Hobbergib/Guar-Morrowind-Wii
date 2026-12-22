/* Guar's stand-in for Bullet's LinearMath/btTransform.h (README.md): where
 * something is, never turned. Bullet multiplies by an identity matrix here,
 * which changes nothing. */
#ifndef BT_TRANSFORM_H
#define BT_TRANSFORM_H

#include "btVector3.h"

/* A turn of nothing. */
class btMatrix3x3
{
  public:
    btMatrix3x3 transposeTimes(const btMatrix3x3 &) const
    {
        return btMatrix3x3();
    }
};

inline const btVector3 &operator*(const btVector3 &v, const btMatrix3x3 &)
{
    return v;
}
inline const btVector3 &operator*(const btMatrix3x3 &, const btVector3 &v)
{
    return v;
}

/* Only btQuaternion(0, 0, 0, 1) is made: no turn. */
class btQuaternion
{
  public:
    btQuaternion(btScalar, btScalar, btScalar, btScalar)
    {
    }
};

class btTransform
{
    btVector3 m_origin;

  public:
    btTransform()
    {
    }
    btTransform(const btQuaternion &, const btVector3 &origin) : m_origin(origin)
    {
    }

    btVector3 operator()(const btVector3 &x) const
    {
        return x + m_origin;
    }
    btVector3 operator*(const btVector3 &x) const
    {
        return x + m_origin;
    }

    /* What this one's inverse makes of t. */
    btTransform inverseTimes(const btTransform &t) const
    {
        btTransform out;
        out.m_origin = t.m_origin - m_origin;
        return out;
    }
    btTransform inverse() const
    {
        btTransform out;
        out.m_origin = -m_origin;
        return out;
    }
    btTransform operator*(const btTransform &t) const
    {
        btTransform out;
        out.m_origin = t.m_origin + m_origin;
        return out;
    }

    btMatrix3x3 getBasis() const
    {
        return btMatrix3x3();
    }
    btVector3 &getOrigin()
    {
        return m_origin;
    }
    const btVector3 &getOrigin() const
    {
        return m_origin;
    }
    void setOrigin(const btVector3 &origin)
    {
        m_origin = origin;
    }
};

#endif

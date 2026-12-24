/* physics/bulletcast.cpp against the PC's own Bullet, bit for bit: the sweep
 * as btCollisionWorld runs it on a triangle, and the contact test
 * (contactPairTest) on a mesh of one. Built only when Bullet with double
 * precision is installed (tests/host/Makefile). */
#include <btBulletCollisionCommon.h>
#include <BulletCollision/CollisionDispatch/btCollisionWorld.h>
#include <BulletCollision/CollisionShapes/btTriangleShape.h>
#include <BulletCollision/NarrowPhaseCollision/btRaycastCallback.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" {
#include "physics/bulletcast.h"
}

static int s_failed;
static unsigned s_seed = 1;

static double rnd(double lo, double hi)
{
    s_seed = s_seed * 1103515245u + 12345u;
    return lo + (hi - lo) * double((s_seed >> 8) & 0xFFFFFF) / double(0x1000000);
}

static bool one_in(int n)
{
    return rnd(0, n) < 1;
}

/* What a sweep of the box finds on one triangle, as Bullet's callbacks. */
struct Cast : btTriangleConvexcastCallback
{
    BulletHit hit;
    bool any = false;
    Cast(const btConvexShape* shape, const btTransform& from, const btTransform& to, const btTransform& it)
        : btTriangleConvexcastCallback(shape, from, to, it, 0)
    {
    }
    btScalar reportHit(const btVector3& normal, const btVector3& point, btScalar fraction, int, int) override
    {
        any = true;
        hit = { fraction, { normal.x(), normal.y(), normal.z() }, { point.x(), point.y(), point.z() } };
        return fraction;
    }
};

struct Touch : btCollisionWorld::ContactResultCallback
{
    double distance = 0, normal[3] = { 0, 0, 0 };
    int count = 0;
    btScalar addSingleResult(btManifoldPoint& p, const btCollisionObjectWrapper*, int, int,
        const btCollisionObjectWrapper*, int, int) override
    {
        count++;
        distance = p.m_distance1;
        for (int k = 0; k < 3; k++)
            normal[k] = p.m_normalWorldOnB[k];
        return 0;
    }
};

/* -0 and 0 are the same number. */
static bool same(const double* a, const double* b, int n)
{
    for (int i = 0; i < n; i++)
        if (!(a[i] == b[i]) && !(std::isnan(a[i]) && std::isnan(b[i])))
            return false;
    return true;
}

static void fail(const char* what, int i, const double* got, const double* want, int n)
{
    if (s_failed++ > 5)
        return;
    std::printf("FAILED %s, case %d:", what, i);
    for (int k = 0; k < n; k++)
        std::printf(" %.17g (%.17g)", got[k], want[k]);
    std::printf("\n");
}

/* A triangle near the origin: land's (on a grid), a wall, a floor, or any. */
static void triangle(double t[3][3])
{
    int kind = int(rnd(0, 5));
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++)
            t[i][k] = float(rnd(-150, 150));
    if (kind == 0) /* land: two sides along the axes, heights in eights */
    {
        double x = 128 * std::floor(rnd(-1, 1)), y = 128 * std::floor(rnd(-1, 1));
        const double corners[3][2] = { { x, y }, { x + 128, y }, { x + 128, y + 128 } };
        for (int i = 0; i < 3; i++)
        {
            t[i][0] = corners[i][0];
            t[i][1] = corners[i][1];
            t[i][2] = 8 * std::floor(rnd(-12, 4));
        }
    }
    else if (kind == 1 || kind == 2) /* flat along an axis: a wall, a floor */
        t[0][kind == 1 ? 0 : 2] = t[1][kind == 1 ? 0 : 2] = t[2][kind == 1 ? 0 : 2] = float(rnd(-120, 60));
    else if (kind == 3) /* small: a step's edge */
        for (int i = 1; i < 3; i++)
            for (int k = 0; k < 3; k++)
                t[i][k] = float(t[0][k] + rnd(-12, 12));
}

int main(int argc, char** argv)
{
    const int count = argc > 1 ? std::atoi(argv[1]) : 300000;
    btDefaultCollisionConfiguration config;
    btCollisionDispatcher dispatcher(&config);
    btDbvtBroadphase broadphase;
    btCollisionWorld world(&dispatcher, &broadphase, &config);
    int hits = 0, touches = 0, deep = 0;
    for (int i = 0; i < count; i++)
    {
        V3 half = { float(rnd(5, 40)), float(rnd(5, 40)), float(rnd(5, 80)) };
        if (one_in(2))
            half = V3{ 29.28f, 28.48f, 66.5f }; /* the player's */
        /* Anywhere in the world: OpenMW's positions are floats there. */
        double w[3] = { 0, 0, 0 };
        if (!one_in(4))
            for (double& k : w)
                k = 128 * std::floor(rnd(-1500, 1500));
        double t[3][3], from[3], to[3];
        triangle(t);
        /* Measured from the world's middle, or from the shape's own. */
        double center[3] = { 0, 0, 0 };
        if (one_in(2))
            for (int k = 0; k < 3; k++)
                center[k] = w[k] + 4 * std::floor(rnd(-1000, 1000));
        int down = one_in(3);
        for (int k = 0; k < 3; k++)
        {
            for (auto& corner : t)
                corner[k] += w[k] - center[k];
            from[k] = float(w[k] + rnd(-90, 90));
            to[k] = float(from[k] + (down ? (k == 2 ? -rnd(1, 90) : 0) : rnd(-20, 20)));
        }

        btBoxShape box(btVector3(half.x, half.y, half.z));
        box.setMargin(0.001f);
        btTransform a = btTransform::getIdentity(), b = a;
        a.setOrigin(btVector3(from[0], from[1], from[2]));
        b.setOrigin(btVector3(to[0], to[1], to[2]));
        btVector3 corners[3];
        for (int c = 0; c < 3; c++)
            corners[c] = btVector3(t[c][0], t[c][1], t[c][2]);
        btTransform placed = btTransform::getIdentity();
        placed.setOrigin(btVector3(center[0], center[1], center[2]));
        Cast theirs(&box, a, b, placed);
        theirs.processTriangle(corners, 0, 0);
        BulletHit ours;
        bool hit = bullet_cast(half, from, to, center, t, &ours);
        double flags[2] = { double(hit), double(theirs.any) };
        if (hit != theirs.any)
            fail("the sweep's hit", i, &flags[0], &flags[1], 1);
        else if (hit && !same(&ours.fraction, &theirs.hit.fraction, 7))
            fail("the sweep", i, &ours.fraction, &theirs.hit.fraction, 7);
        hits += hit;

        /* Asked as from a box that starts touching: the same, this way and,
         * remembering how it stands there, any other. */
        for (int way = 0; way < 3; way++)
        {
            BulletHit again;
            hit = bullet_cast(half, from, to, center, t, &ours);
            bool touching = bullet_cast_touching(half, from, to, center, t, &again);
            flags[0] = touching;
            flags[1] = hit;
            if (touching != hit)
                fail("the sweep from where it touches", i, &flags[0], &flags[1], 1);
            else if (hit && !same(&again.fraction, &ours.fraction, 7))
                fail("the sweep from where it touches", i, &again.fraction, &ours.fraction, 7);
            for (int k = 0; k < 3; k++)
                to[k] = one_in(4) ? from[k] : double(float(from[k] + rnd(-20, 20)));
        }

        /* The world's shapes are big (their size sets how near counts as
         * touching, when it's the lesser): a far triangle stands for them. */
        btTriangleMesh mesh;
        mesh.addTriangle(corners[0], corners[1], corners[2]);
        btVector3 far = corners[0] + btVector3(5000, 5000, 5000);
        mesh.addTriangle(far, far + btVector3(1, 0, 0), far + btVector3(0, 1, 0));
        btBvhTriangleMeshShape shape(&mesh, true);
        btCollisionObject me, it;
        me.setCollisionShape(&box);
        me.setWorldTransform(a);
        it.setCollisionShape(&shape);
        it.setWorldTransform(placed);
        Touch contact;
        world.contactPairTest(&me, &it, contact);
        double got[4] = { 0, 0, 0, 0 }, want[4] = { contact.distance, contact.normal[0], contact.normal[1], contact.normal[2] };
        bool touch = bullet_touch(half, from, center, t, &got[0], &got[1]);
        flags[0] = touch;
        flags[1] = contact.count;
        if (int(touch) != contact.count)
            fail("the contact", i, &flags[0], &flags[1], 1);
        else if (touch && !same(got, want, 4))
            fail("the contact's depth", i, got, want, 4);
        touches += touch;
        deep += touch && got[0] < 0;
    }
    std::printf("bulletcast: %d boxes and triangles against Bullet %d: %d swept into, %d touching, %d of them "
                "overlapping; %d differ\n",
        count, btGetVersion(), hits, touches, deep, s_failed);
    return s_failed ? 1 : 0;
}

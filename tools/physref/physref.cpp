// physref - Guar's movement against OpenMW's, step by step, on the PC.
//
// Each scene's triangles go into a Bullet world for OpenMW's own
// MovementSolver (third_party/openmw/apps/openmw/mwphysics, unchanged, on
// Ubuntu's or Arch's Bullet) and to Guar's mover (source/physics/mover.c).
// Both are moved the same way at OpenMW's physics rate (60 steps a second),
// OpenMW's actor as its physics thread does each step: unstuck, then move.
// Prints, for each scene, how far apart they ever were and whether they
// agreed on standing; with -v, every step.
//
// Exit status: 0 if every scene stays within its tolerance, 1 if not.

#include <BulletCollision/CollisionShapes/btHeightfieldTerrainShape.h>
#include <btBulletCollisionCommon.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "components/bullethelpers/heightfield.hpp"
#include "mwphysics/actor.hpp"
#include "mwphysics/collisiontype.hpp"
#include "mwphysics/movementsolver.hpp"
#include "mwphysics/physicssystem.hpp"

extern "C" {
#include "physics/landgrid.h"
#include "physics/mover.h"
}

namespace
{
    constexpr float kStep = 1.0f / 60.0f; // OpenMW's default physics framerate

    struct Input
    {
        V3 movement; // world units a second; z above 0 jumps
        int steps;
    };

    struct Scene
    {
        std::string name;
        std::vector<PhysTri> tris;
        std::vector<PhysBox> actors; // other actors' boxes, standing still
        V3 feet;
        V3 half = { 29.0f, 29.0f, 66.5f }; // base_anim.nif's box (Guar's default)
        bool placed = true; // put down onto the ground first (traceDown)
        std::vector<Input> inputs;
        float tolerance = 0.001f; // units apart, at most: the same numbers, in fact
        // A cell's land: 65 x 65 heights in eighths of a unit, as a .gtr
        // stores them (none: no land), and which cell it is.
        std::vector<int16_t> land;
        int land_x = 0, land_y = 0;
    };

    constexpr float kCellSize = 8192.0f;
    constexpr float kHeightUnit = 8.0f;

    // Guar's side of the land: its triangles, all of them, as the box sweeps
    // meet them, or (ray) as Bullet's rays do: physics/landgrid.h.
    std::vector<PhysTri> land_triangles(const Scene& s, bool ray = false)
    {
        std::vector<PhysTri> out(2 * LANDGRID_QUADS * LANDGRID_QUADS);
        const float lo[3] = { -1e9f, -1e9f, -1e9f }, hi[3] = { 1e9f, 1e9f, 1e9f }, origin[3] = { 0, 0, 0 };
        float x0 = s.land_x * kCellSize, y0 = s.land_y * kCellSize;
        int n = ray ? landgrid_collect_ray(s.land.data(), kHeightUnit, x0, y0, lo, hi, origin, out.data(),
                          int(out.size()))
                    : landgrid_collect(s.land.data(), kHeightUnit, x0, y0, lo, hi, origin, out.data(),
                          int(out.size()));
        out.resize(n);
        return out;
    }

    V3 v3(float x, float y, float z)
    {
        return V3{ x, y, z };
    }

    void quad(Scene& s, V3 a, V3 b, V3 c, V3 d)
    {
        s.tris.push_back(PhysTri{ { a, b, c } });
        s.tris.push_back(PhysTri{ { a, c, d } });
    }

    // A level floor at height z over [x0, x1] x [y0, y1].
    void floor_at(Scene& s, float x0, float x1, float y0, float y1, float z)
    {
        quad(s, v3(x0, y0, z), v3(x1, y0, z), v3(x1, y1, z), v3(x0, y1, z));
    }

    // A wall across x = x0 from z0 to z1, for y in [y0, y1].
    void wall_x(Scene& s, float x0, float y0, float y1, float z0, float z1)
    {
        quad(s, v3(x0, y0, z0), v3(x0, y1, z0), v3(x0, y1, z1), v3(x0, y0, z1));
    }

    // A ramp rising along +x from (x0, z0) at angle degrees, for length.
    void ramp(Scene& s, float x0, float z0, float degrees, float length, float y0, float y1)
    {
        float a = degrees * float(M_PI) / 180.0f;
        float x1 = x0 + length * std::cos(a), z1 = z0 + length * std::sin(a);
        quad(s, v3(x0, y0, z0), v3(x1, y0, z1), v3(x1, y1, z1), v3(x0, y1, z0));
    }

    // ------------------------------------------------------------------
    // OpenMW's side
    // ------------------------------------------------------------------

    class OpenMW
    {
    public:
        explicit OpenMW(const Scene& scene)
            : mDispatcher(&mConfig)
            , mWorld(&mDispatcher, &mBroadphase, &mConfig)
            , mBox(btVector3(scene.half.x, scene.half.y, scene.half.z))
            , mHalfZ(scene.half.z)
        {
            mWorld.setForceUpdateAllAabbs(false); // as PhysicsSystem
            for (const PhysTri& t : scene.tris)
                mMesh.addTriangle(bt(t.v[0]), bt(t.v[1]), bt(t.v[2]));
            if (!scene.tris.empty()) // Bullet can't build an empty one
            {
                mShape = std::make_unique<btBvhTriangleMeshShape>(&mMesh, true);
                mStatic.setCollisionShape(mShape.get());
                mStatic.setUserPointer(&mObject);
                mWorld.addCollisionObject(&mStatic, MWPhysics::CollisionType_World,
                    MWPhysics::CollisionType_Actor | MWPhysics::CollisionType_HeightMap
                        | MWPhysics::CollisionType_Projectile);
            }
            if (!scene.land.empty())
                addLand(scene);

            // Actor::Actor: an axis-aligned box with a tiny margin.
            mBox.setMargin(0.001f);
            mActor.setCollisionFlags(btCollisionObject::CF_KINEMATIC_OBJECT);
            mActor.setActivationState(DISABLE_DEACTIVATION);
            mActor.setCollisionShape(&mBox);
            mWorld.addCollisionObject(&mActor, MWPhysics::CollisionType_Actor,
                MWPhysics::CollisionType_World | MWPhysics::CollisionType_HeightMap | MWPhysics::CollisionType_Actor
                    | MWPhysics::CollisionType_Projectile | MWPhysics::CollisionType_Door);

            // Other actors: boxes like the player's (Actor::Actor), in the
            // actors' collision group.
            for (const PhysBox& b : scene.actors)
            {
                auto shape = std::make_unique<btBoxShape>(btVector3(b.half.x, b.half.y, b.half.z));
                shape->setMargin(0.001f);
                auto object = std::make_unique<btCollisionObject>();
                object->setCollisionFlags(btCollisionObject::CF_KINEMATIC_OBJECT);
                object->setCollisionShape(shape.get());
                btTransform t;
                t.setIdentity();
                t.setOrigin(bt(b.center));
                object->setWorldTransform(t);
                mWorld.addCollisionObject(object.get(), MWPhysics::CollisionType_Actor,
                    MWPhysics::CollisionType_World | MWPhysics::CollisionType_HeightMap
                        | MWPhysics::CollisionType_Actor | MWPhysics::CollisionType_Projectile
                        | MWPhysics::CollisionType_Door);
                mOtherShapes.push_back(std::move(shape));
                mOthers.push_back(std::move(object));
            }

            mPosition = osg::Vec3f(scene.feet.x, scene.feet.y, scene.feet.z);
            place();
            if (scene.placed)
            {
                MWPhysics::Actor actor;
                actor.mCollisionObject = &mActor;
                actor.mCollisionObjectPosition = mPosition + osg::Vec3f(0, 0, mHalfZ);
                MWWorld::Ptr ptr;
                ptr.mRefData.mPosition.mPos = mPosition;
                mPosition = MWPhysics::MovementSolver::traceDown(ptr, mPosition, &actor, &mWorld, 2000.0f);
                mOnGround = actor.mOnGround;
                mOnSlope = actor.mOnSlope;
                place();
            }
        }

        // The scene's triangles as Bullet's tree gives them, which is how the
        // converter puts them in a pack (tools/converter/bvhorder.py).
        std::vector<PhysTri> inBulletsOrder()
        {
            struct Take : btTriangleCallback
            {
                std::vector<PhysTri> got;
                void processTriangle(btVector3* t, int, int) override
                {
                    PhysTri tri;
                    for (int k = 0; k < 3; k++)
                        tri.v[k] = V3{ float(t[k].x()), float(t[k].y()), float(t[k].z()) };
                    got.push_back(tri);
                }
            } take;
            if (mShape)
                mShape->processAllTriangles(&take, btVector3(-1e6, -1e6, -1e6), btVector3(1e6, 1e6, 1e6));
            return take.got;
        }

        // One physics step (mtphysics.cpp: InitPosition, PreStep, Move,
        // UpdatePosition, Sync).
        void step(const V3& movement)
        {
            MWPhysics::ActorFrameData fd;
            fd.mPosition = mPosition;
            fd.mInertia = mInertia;
            fd.mIsOnGround = mOnGround;
            fd.mWasOnGround = mOnGround;
            fd.mIsOnSlope = mOnSlope;
            fd.mCollisionObject = &mActor;
            fd.mSwimLevel = -1e30f; // no water
            fd.mWaterlevel = -1e30f;
            fd.mMovement = osg::Vec3f(movement.x, movement.y, movement.z);
            fd.mRotation = osg::Vec2f(0, 0); // the movement is in world space already
            fd.mHalfExtentsZ = mHalfZ;
            fd.mStuckFrames = mStuckFrames;
            fd.mLastStuckPosition = mLastStuckPosition;

            MWPhysics::MovementSolver::unstuck(fd, &mWorld);
            if (std::getenv("PHYSREF_DEBUG"))
                std::printf("    openmw unstuck -> %.3f %.3f %.3f (stuck %u)\n", fd.mPosition.x(), fd.mPosition.y(),
                    fd.mPosition.z(), fd.mStuckFrames);
            mPosition = fd.mPosition;
            place();
            MWPhysics::MovementSolver::move(fd, kStep, &mWorld, mWorldData);
            mPosition = fd.mPosition;
            place();
            mOnGround = fd.mIsOnGround;
            mOnSlope = fd.mIsOnSlope;
            mInertia = fd.mInertia;
            mStuckFrames = fd.mStuckFrames;
            mLastStuckPosition = fd.mLastStuckPosition;
        }

        osg::Vec3f mPosition; // the feet
        osg::Vec3f mInertia;
        bool mOnGround = false;
        bool mOnSlope = false;

    private:
        static btVector3 bt(const V3& v) { return btVector3(v.x, v.y, v.z); }

        // A cell's land as OpenMW's scene.cpp and HeightField's constructor
        // (apps/openmw/mwphysics/heightfield.cpp) make it: Bullet's
        // heightfield of the land's float heights, split in a checkerboard.
        void addLand(const Scene& scene)
        {
            const int verts = LANDGRID_VERTS, size = int(kCellSize);
            mHeights.resize(scene.land.size());
            float minH = 1e30f, maxH = -1e30f;
            for (size_t i = 0; i < scene.land.size(); i++)
            {
                mHeights[i] = scene.land[i] * kHeightUnit; // OpenMW's LandData::mHeights
                minH = std::min(minH, mHeights[i]);
                maxH = std::max(maxH, mHeights[i]);
            }
#if BT_BULLET_VERSION < 310
            mScalarHeights.assign(mHeights.begin(), mHeights.end());
            mLand = std::make_unique<btHeightfieldTerrainShape>(
                verts, verts, mScalarHeights.data(), 1, minH, maxH, 2, PHY_FLOAT, false);
#else
            mLand = std::make_unique<btHeightfieldTerrainShape>(verts, verts, mHeights.data(), minH, maxH, 2, false);
#endif
            mLand->setUseDiamondSubdivision(true);
            const float scaling = static_cast<float>(size) / static_cast<float>(verts - 1);
            mLand->setLocalScaling(btVector3(scaling, scaling, 1));
#if BT_BULLET_VERSION >= 289
            mLand->buildAccelerator();
#endif
            const btTransform transform(btQuaternion::getIdentity(),
                BulletHelpers::getHeightfieldShift(scene.land_x, scene.land_y, size, minH, maxH));
            mLandObject.setCollisionShape(mLand.get());
            mLandObject.setWorldTransform(transform);
            mWorld.addCollisionObject(&mLandObject, MWPhysics::CollisionType_HeightMap,
                MWPhysics::CollisionType_Actor | MWPhysics::CollisionType_Projectile);
        }

        // Actor::updateCollisionObjectPosition: the box's center over the feet.
        void place()
        {
            btTransform t;
            t.setIdentity();
            t.setOrigin(btVector3(mPosition.x(), mPosition.y(), mPosition.z() + mHalfZ));
            mActor.setWorldTransform(t);
            mWorld.updateSingleAabb(&mActor);
        }

        btDefaultCollisionConfiguration mConfig;
        btCollisionDispatcher mDispatcher;
        btDbvtBroadphase mBroadphase;
        btCollisionWorld mWorld;
        btTriangleMesh mMesh;
        std::unique_ptr<btBvhTriangleMeshShape> mShape;
        btCollisionObject mStatic;
        MWPhysics::Object mObject;
        std::vector<float> mHeights;
        std::vector<btScalar> mScalarHeights;
        std::unique_ptr<btHeightfieldTerrainShape> mLand;
        btCollisionObject mLandObject;
        btBoxShape mBox;
        btCollisionObject mActor;
        std::vector<std::unique_ptr<btBoxShape>> mOtherShapes;
        std::vector<std::unique_ptr<btCollisionObject>> mOthers;
        float mHalfZ;
        MWPhysics::WorldFrameData mWorldData;
        unsigned int mStuckFrames = 0;
        osg::Vec3f mLastStuckPosition;
    };

    // ------------------------------------------------------------------
    // Running a scene
    // ------------------------------------------------------------------

    // Physics steps a frame: 1 is 60 fps, 2 is 30 fps (--frames 2).
    int s_frame_steps = 1;
    bool s_quiet = false; // only what differs, and the summary (--quiet)

    bool run(const Scene& scene, bool verbose)
    {
        OpenMW omw(scene);
        // Guar's: the scene's triangles and the land's (scene/player.c
        // gathers both, scene/terrain.c through physics/landgrid.c).
        std::vector<PhysTri> tris = omw.inBulletsOrder(), ray_tris = tris;
        if (!scene.land.empty())
        {
            std::vector<PhysTri> land = land_triangles(scene), ray_land = land_triangles(scene, true);
            tris.insert(tris.end(), land.begin(), land.end());
            ray_tris.insert(ray_tris.end(), ray_land.begin(), ray_land.end());
        }
        // The land measured from its own middle, as OpenMW's shape is
        // (scene/terrain.c's terrain_shape_center); the rest is a mesh
        // standing at the world's.
        PhysShape shapes[2] = { { int(scene.tris.size()), v3(0, 0, 0) } };
        if (!scene.land.empty())
        {
            const auto [low, high] = std::minmax_element(scene.land.begin(), scene.land.end());
            shapes[1] = { int(tris.size()),
                v3((scene.land_x + 0.5f) * kCellSize, (scene.land_y + 0.5f) * kCellSize,
                    (*high * kHeightUnit + *low * kHeightUnit) * 0.5f) };
        }
        const PhysTris near = { tris.data(), int(tris.size()), v3(0, 0, 0), shapes, scene.land.empty() ? 1 : 2 };
        Mover guar;
        mover_init(&guar, scene.feet, scene.half);
        if (scene.placed)
        {
            PhysWorld below = { near, nullptr, 0 };
            mover_trace_down(&guar, 2000.0f, &below, ray_tris.data(), int(ray_tris.size()));
        }

        float worst = 0.0f;
        int worst_step = 0, ground_disagree = 0, first_disagree = -1, step = 0;
        auto compare = [&](const char* when) {
            float dx = omw.mPosition.x() - guar.feet.x, dy = omw.mPosition.y() - guar.feet.y,
                  dz = omw.mPosition.z() - guar.feet.z;
            float d = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (d > worst)
            {
                worst = d;
                worst_step = step;
            }
            bool agree = omw.mOnGround == guar.on_ground && omw.mOnSlope == guar.on_slope;
            if (!agree)
            {
                ground_disagree++;
                if (first_disagree < 0)
                    first_disagree = step;
            }
            if (verbose)
                std::printf("  %-5s %4d openmw %9.3f %9.3f %9.3f %s%s | guar %9.3f %9.3f %9.3f %s%s | %.3f\n", when,
                    step, omw.mPosition.x(), omw.mPosition.y(), omw.mPosition.z(), omw.mOnGround ? "G" : "-",
                    omw.mOnSlope ? "S" : "-", guar.feet.x, guar.feet.y, guar.feet.z, guar.on_ground ? "G" : "-",
                    guar.on_slope ? "S" : "-", d);
        };
        compare("start");
        // Frames of s_frame_steps physics steps each (1: 60 fps; 2: 30 fps),
        // each with the frame's movement, a jump's too, as OpenMW's frame
        // data keeps it for all the frame's steps (physicssystem.cpp); Guar
        // steps as scene/player.c does: unstuck, then move.
        for (const Input& in : scene.inputs)
        {
            for (int frame = 0; frame * s_frame_steps < in.steps; frame++)
            {
                V3 movement = in.movement;
                if (frame > 0)
                    movement.z = 0.0f; // a jump is one frame's upward movement
                for (int k = 0; k < s_frame_steps; k++)
                {
                    omw.step(movement);
                    PhysWorld world = { near, scene.actors.data(), int(scene.actors.size()) };
                    mover_unstuck(&guar, movement, &world);
                    mover_move(&guar, movement, kStep, &world);
                    step++;
                }
                compare("frame");
            }
        }
        bool ok = worst <= scene.tolerance && ground_disagree == 0;
        if (ok && s_quiet)
            return true;
        std::printf("%s %-28s apart at most %7.3f (step %d)", ok ? "ok  " : "DIFF", scene.name.c_str(), worst,
            worst_step);
        if (ground_disagree)
            std::printf(", standing disagrees on %d steps (first %d)", ground_disagree, first_disagree);
        std::printf("; ends openmw %.1f %.1f %.1f, guar %.1f %.1f %.1f\n", omw.mPosition.x(), omw.mPosition.y(),
            omw.mPosition.z(), guar.feet.x, guar.feet.y, guar.feet.z);
        return ok;
    }

    // ------------------------------------------------------------------
    // The scenes
    // ------------------------------------------------------------------

    // Rolling hills (slopes to about 35 degrees at 12, past the 46 degrees
    // that can be walked up at 22).
    std::vector<int16_t> rolling_land(float amplitude)
    {
        std::vector<int16_t> h(LANDGRID_VERTS * LANDGRID_VERTS);
        for (int y = 0; y < LANDGRID_VERTS; y++)
            for (int x = 0; x < LANDGRID_VERTS; x++)
                h[y * LANDGRID_VERTS + x] = int16_t(std::lround(
                    amplitude * (std::sin(x * 0.35f) * std::cos(y * 0.27f) + 0.5f * std::sin((x + y) * 0.9f))));
        return h;
    }

    std::vector<Scene> scenes()
    {
        std::vector<Scene> out;
        const float walk = 150.0f, run = 300.0f;

        {
            Scene s{ "flat walk" };
            floor_at(s, -2000, 2000, -2000, 2000, 0);
            s.feet = v3(0, 0, 0);
            s.inputs = { { v3(walk, 0, 0), 120 }, { v3(0, run, 0), 60 } };
            out.push_back(s);
        }
        {
            Scene s{ "fall onto floor" };
            floor_at(s, -2000, 2000, -2000, 2000, 0);
            s.feet = v3(0, 0, 500);
            s.placed = false;
            s.inputs = { { v3(0, 0, 0), 120 } };
            out.push_back(s);
        }
        for (float h : { 10.0f, 30.0f, 50.0f, 61.0f, 63.0f, 80.0f, 150.0f })
        {
            for (float speed : { walk, run })
            {
                Scene s{ "ledge down " + std::to_string(int(h)) + (speed == run ? " run" : " walk") };
                floor_at(s, -500, 100, -500, 500, 0);
                floor_at(s, 100, 2000, -500, 500, -h);
                wall_x(s, 100, -500, 500, -h, 0);
                s.feet = v3(0, 0, 0);
                s.inputs = { { v3(speed, 0, 0), 90 }, { v3(0, 0, 0), 60 } };
                out.push_back(s);
            }
        }
        for (float h : { 10.0f, 20.0f, 33.0f, 35.0f, 50.0f })
        {
            Scene s{ "step up " + std::to_string(int(h)) };
            floor_at(s, -500, 100, -500, 500, 0);
            floor_at(s, 100, 2000, -500, 500, h);
            wall_x(s, 100, -500, 500, 0, h);
            s.feet = v3(0, 0, 0);
            s.inputs = { { v3(walk, 0, 0), 90 } };
            out.push_back(s);
        }
        {
            Scene s{ "stairs up and down" };
            floor_at(s, -500, 100, -500, 500, 0);
            float x = 100, z = 0;
            for (int i = 0; i < 10; i++)
            {
                wall_x(s, x, -500, 500, z, z + 16);
                z += 16;
                floor_at(s, x, x + 32, -500, 500, z);
                x += 32;
            }
            floor_at(s, x, x + 1000, -500, 500, z);
            s.feet = v3(0, 0, 0);
            s.inputs = { { v3(walk, 0, 0), 240 }, { v3(-run, 0, 0), 120 } };
            out.push_back(s);
        }
        for (float deg : { 20.0f, 40.0f, 45.0f, 47.0f, 55.0f, 70.0f })
        {
            Scene up{ "slope " + std::to_string(int(deg)) + " up" };
            floor_at(up, -500, 100, -500, 500, 0);
            ramp(up, 100, 0, deg, 600, -500, 500);
            up.feet = v3(0, 0, 0);
            up.inputs = { { v3(walk, 0, 0), 180 } };
            out.push_back(up);

            Scene down{ "slope " + std::to_string(int(deg)) + " down" };
            floor_at(down, -500, 100, -500, 500, 0);
            ramp(down, 100, 0, deg, 600, -500, 500);
            float a = deg * float(M_PI) / 180.0f;
            down.feet = v3(100 + 400 * std::cos(a), 0, 400 * std::sin(a) + 100);
            down.inputs = { { v3(-walk, 0, 0), 180 } };
            out.push_back(down);

            // Dropped from just above, so both land on it the same way.
            Scene slide{ "slope " + std::to_string(int(deg)) + " slide" };
            floor_at(slide, -500, 100, -500, 500, 0);
            ramp(slide, 100, 0, deg, 600, -500, 500);
            slide.feet = v3(100 + 300 * std::cos(a), 0, (300 * std::cos(a) + 29) * std::tan(a) + 3);
            slide.placed = false;
            slide.inputs = { { v3(0, 0, 0), 180 } };
            out.push_back(slide);

            Scene stand{ "slope " + std::to_string(int(deg)) + " standing" };
            floor_at(stand, -500, 100, -500, 500, 0);
            ramp(stand, 100, 0, deg, 600, -500, 500);
            stand.feet = v3(100 + 300 * std::cos(a), 0, 300 * std::sin(a) + 100);
            stand.inputs = { { v3(0, 0, 0), 180 } };
            // Placed by the thin line straight down (traceDown), on the steep
            // ones the box starts deep in the slope, and nothing pushes it out
            // while it isn't trying to move. Sweeps that start inside pick the
            // way out by Bullet's contact on one side and the separating axes
            // on the other, which break ties differently: a little drift.
            if (deg > 60.0f)
                stand.tolerance = 4.0f;
            out.push_back(stand);
        }
        {
            Scene s{ "wall slide" };
            floor_at(s, -2000, 2000, -2000, 2000, 0);
            wall_x(s, 200, -2000, 2000, 0, 300);
            s.feet = v3(0, 0, 0);
            s.inputs = { { v3(walk, walk, 0), 180 } };
            out.push_back(s);
        }
        {
            Scene s{ "acute corner" };
            floor_at(s, -2000, 2000, -2000, 2000, 0);
            quad(s, v3(300, 0, 0), v3(0, 300, 0), v3(0, 300, 300), v3(300, 0, 300));
            quad(s, v3(300, 0, 0), v3(0, -300, 0), v3(0, -300, 300), v3(300, 0, 300));
            s.feet = v3(0, 0, 0);
            s.inputs = { { v3(walk, 10, 0), 180 } };
            out.push_back(s);
        }
        {
            Scene s{ "jump moving" };
            floor_at(s, -2000, 2000, -2000, 2000, 0);
            s.feet = v3(0, 0, 0);
            s.inputs = { { v3(200, 0, 0), 30 }, { v3(204, 0, 204), 90 } };
            out.push_back(s);
        }
        {
            Scene s{ "jump onto ledge" };
            floor_at(s, -500, 100, -500, 500, 0);
            floor_at(s, 100, 2000, -500, 500, 60);
            wall_x(s, 100, -500, 500, 0, 60);
            s.feet = v3(0, 0, 0);
            s.inputs = { { v3(200, 0, 0), 10 }, { v3(204, 0, 204), 90 } };
            out.push_back(s);
        }
        // Other actors (a rat's box, a guar's), standing still.
        const V3 rat = { 20, 20, 15 }, guar = { 60, 60, 60 };
        {
            Scene s{ "actor too low to step" };
            floor_at(s, -2000, 2000, -2000, 2000, 0);
            s.actors = { { v3(200, 0, 16), rat } };
            s.feet = v3(0, 0, 0);
            s.inputs = { { v3(walk, 0, 0), 120 } };
            out.push_back(s);
        }
        {
            Scene s{ "actor slid along" };
            floor_at(s, -2000, 2000, -2000, 2000, 0);
            s.actors = { { v3(200, 0, 61), guar } };
            s.feet = v3(0, -30, 0);
            s.inputs = { { v3(walk, 40, 0), 180 } };
            out.push_back(s);
        }
        {
            Scene s{ "actor stood on" };
            floor_at(s, -2000, 2000, -2000, 2000, 0);
            s.actors = { { v3(0, 0, 60), guar } };
            s.feet = v3(0, 0, 200);
            s.placed = false;
            s.inputs = { { v3(0, 0, 0), 120 }, { v3(walk, 0, 0), 120 } };
            out.push_back(s);
        }
        {
            Scene s{ "actor jumped onto" };
            floor_at(s, -2000, 2000, -2000, 2000, 0);
            s.actors = { { v3(150, 0, 16), rat } };
            s.feet = v3(0, 0, 0);
            s.inputs = { { v3(200, 0, 0), 20 }, { v3(204, 0, 204), 90 } };
            out.push_back(s);
        }
        for (float dir : { -1.0f, 1.0f })
        {
            Scene s{ dir < 0 ? "actor overlapped, away" : "actor overlapped, towards" };
            floor_at(s, -2000, 2000, -2000, 2000, 0);
            s.actors = { { v3(40, 10, 67.5f), v3(29, 29, 66.5f) } };
            s.feet = v3(0, 0, 0);
            s.inputs = { { v3(dir * walk, 0, 0), 60 }, { v3(0, walk, 0), 60 } };
            out.push_back(s);
        }
        {
            Scene s{ "started inside a wall" };
            floor_at(s, -2000, 2000, -2000, 2000, 0);
            quad(s, v3(10, -200, 0), v3(10, 200, 0), v3(10, 200, 300), v3(10, -200, 300));
            s.feet = v3(0, 0, 0);
            // Not straight at it: Bullet's contacts whose way out is square to
            // the movement count or not by rounding, the separating axes' do.
            s.inputs = { { v3(walk, 20, 0), 60 } };
            out.push_back(s);
        }

        // Land: Bullet's heightfield on OpenMW's side, Guar's triangles of
        // the same heights on the other, split the same way or not. Rolling
        // hills, and an egg crate whose every square's split decides where
        // the ground is.
        auto egg_crate = [](int16_t up) {
            std::vector<int16_t> h(LANDGRID_VERTS * LANDGRID_VERTS);
            for (int y = 0; y < LANDGRID_VERTS; y++)
                for (int x = 0; x < LANDGRID_VERTS; x++)
                    h[y * LANDGRID_VERTS + x] = ((x + y) & 1) ? up : 0;
            return h;
        };
        struct LandWalk
        {
            const char* name;
            float amplitude; // 0: the egg crate
            int cell_x, cell_y;
            V3 direction; // a second's movement
        };
        for (const LandWalk& w : std::initializer_list<LandWalk>{
                 { "land walk east", 12, 0, 0, v3(walk, 0, 0) },
                 { "land walk north", 12, 0, 0, v3(0, walk, 0) },
                 { "land run diagonal", 12, -2, -9, v3(run * 0.7071f, run * 0.7071f, 0) },
                 { "land run askew", 12, 3, -4, v3(-run * 0.94f, run * 0.34f, 0) },
                 { "land steep walk", 22, 0, 0, v3(walk * 0.8f, walk * 0.6f, 0) },
                 { "land steep run", 22, -1, 1, v3(-run * 0.6f, -run * 0.8f, 0) },
                 { "land egg crate walk", 0, 0, 0, v3(walk, 0, 0) },
                 { "land egg crate diagonal", 0, -2, -9, v3(walk * 0.7071f, walk * 0.7071f, 0) },
             })
        {
            Scene s{ w.name };
            s.land = w.amplitude > 0 ? rolling_land(w.amplitude) : egg_crate(6);
            s.land_x = w.cell_x;
            s.land_y = w.cell_y;
            // The .01: from y + 11, the steep run's box side lands exactly on
            // a line between two rows of squares (step 42), where which of
            // the two triangles Bullet reports first is its rounding's call
            // (GJK's fractions differ in the last bits). The random land
            // survey (--survey) counts how often that kind of thing shows.
            s.feet = v3(w.cell_x * kCellSize + 4096 + 37, w.cell_y * kCellSize + 4096 + 11.01f, 600);
            s.inputs = { { w.direction, 240 }, { v3(0, 0, 0), 30 }, { v3(-w.direction.x, -w.direction.y, 0), 120 } };
            out.push_back(s);
        }
        {
            // Dropped onto the land, and standing where the split matters.
            Scene s{ "land egg crate drop" };
            s.land = egg_crate(6);
            s.feet = v3(4096 + 64, 4096 + 64, 300);
            s.placed = false;
            s.inputs = { { v3(0, 0, 0), 120 } };
            out.push_back(s);
        }
        return out;
    }

    // The same numbers each time, from a seed.
    struct Random
    {
        unsigned seed = 12345;
        float operator()(float lo, float hi)
        {
            seed = seed * 1103515245u + 12345u;
            return lo + (hi - lo) * float((seed >> 8) & 0xFFFF) / 65536.0f;
        }
    };

    // Walks over random rolling land.
    std::vector<Scene> land_survey(int count)
    {
        std::vector<Scene> out;
        const float walk = 150.0f, run = 300.0f;
        Random rnd;
        const float amplitudes[] = { 12, 22, 30 };
        for (int i = 0; i < count; i++)
        {
            Scene s{ "random land " + std::to_string(i) };
            s.land = rolling_land(amplitudes[i % 3]);
            s.land_x = int(rnd(0, 8)) - 4;
            s.land_y = int(rnd(0, 8)) - 4;
            float a = rnd(0, 6.2831853f), speed = (i & 1) ? run : walk * rnd(0.5f, 1.5f);
            V3 d = v3(speed * std::cos(a), speed * std::sin(a), 0);
            float x = rnd(2048, 6144), y = rnd(2048, 6144);
            s.feet = v3(s.land_x * kCellSize + x, s.land_y * kCellSize + y, 900);
            s.inputs = { { d, 240 }, { v3(0, 0, 0), 30 }, { v3(-d.x, -d.y, 0), 120 } };
            out.push_back(s);
        }
        return out;
    }

    // A box (a crate, a plank, a step) standing at center, turned about z
    // and tipped about its own x: whole units and turns now and then, as
    // placed by hand, so that things line up.
    void crate(Scene& s, V3 center, V3 half, float turn, float tip)
    {
        V3 c[8];
        for (int k = 0; k < 8; k++)
        {
            float x = k & 1 ? half.x : -half.x, y = k & 2 ? half.y : -half.y, z = k & 4 ? half.z : -half.z;
            float y1 = y * std::cos(tip) - z * std::sin(tip), z1 = y * std::sin(tip) + z * std::cos(tip);
            c[k] = v3(center.x + x * std::cos(turn) - y1 * std::sin(turn),
                center.y + x * std::sin(turn) + y1 * std::cos(turn), center.z + z1);
        }
        quad(s, c[0], c[2], c[3], c[1]);
        quad(s, c[4], c[5], c[7], c[6]);
        quad(s, c[0], c[1], c[5], c[4]);
        quad(s, c[2], c[6], c[7], c[3]);
        quad(s, c[0], c[4], c[6], c[2]);
        quad(s, c[1], c[3], c[7], c[5]);
    }

    // Any way, or now and then straight along an axis.
    float neat_turn(Random& rnd)
    {
        float a = rnd(0, 6.2831853f);
        return rnd(0, 1) < 0.3f ? 1.5707963f * std::floor(a / 1.5707963f) : a;
    }

    // Walks among random crates, planks, steps and tipped slabs on a floor.
    std::vector<Scene> clutter_survey(int count)
    {
        std::vector<Scene> out;
        Random rnd;
        for (int i = 0; i < count; i++)
        {
            Scene s{ "random clutter " + std::to_string(i) };
            floor_at(s, -1500, 1500, -1500, 1500, 0);
            for (int k = 0; k < 60; k++)
            {
                bool neat = rnd(0, 1) < 0.5f; // lined up with the world, on whole units
                V3 half = v3(rnd(8, 90), rnd(8, 90), rnd(2, 45));
                V3 at = v3(rnd(-600, 600), rnd(-600, 600), rnd(-10, 50));
                float turn = rnd(0, 6.2831853f), tip = rnd(0, 1) < 0.3f ? rnd(-0.9f, 0.9f) : 0.0f;
                if (neat)
                {
                    half = v3(std::floor(half.x), std::floor(half.y), std::floor(half.z));
                    at = v3(8 * std::floor(at.x / 8), 8 * std::floor(at.y / 8), half.z + 8 * std::floor(rnd(0, 4)));
                    turn = tip = 0.0f;
                }
                crate(s, at, half, turn, tip);
            }
            float a = neat_turn(rnd), speed = (i & 1) ? 300.0f : 150.0f;
            V3 d = v3(speed * std::cos(a), speed * std::sin(a), 0);
            s.feet = v3(std::floor(rnd(-300, 300)), std::floor(rnd(-300, 300)), 300);
            s.inputs = { { d, 150 }, { v3(-d.y, d.x, 0), 90 }, { v3(-d.x, -d.y, 0), 120 } };
            out.push_back(s);
        }
        return out;
    }
}

int main(int argc, char** argv)
{
    bool verbose = false;
    const char* only = nullptr;
    int surveyed = 0;
    bool clutter = false;
    for (int i = 1; i < argc; i++)
    {
        if (!std::strcmp(argv[i], "-v"))
            verbose = true;
        else if (!std::strcmp(argv[i], "--quiet"))
            s_quiet = true;
        else if (!std::strcmp(argv[i], "--frames") && i + 1 < argc)
            s_frame_steps = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--survey") && i + 1 < argc)
            surveyed = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--clutter") && i + 1 < argc)
        {
            surveyed = std::atoi(argv[++i]);
            clutter = true;
        }
        else
            only = argv[i];
    }
    int failed = 0, count = 0;
    for (const Scene& s : surveyed > 0 ? (clutter ? clutter_survey(surveyed) : land_survey(surveyed)) : scenes())
    {
        if (only && s.name.find(only) == std::string::npos)
            continue;
        count++;
        if (!run(s, verbose))
            failed++;
    }
    if (surveyed > 0)
    {
        std::printf("physref: %d of %d random walks over %s agree with OpenMW\n", count - failed, count,
            clutter ? "clutter" : "land");
        return failed ? 1 : 0;
    }
    std::printf("physref: %d of %d scenes agree with OpenMW at %d fps\n", count - failed, count,
        60 / s_frame_steps);
    return failed ? 1 : 0;
}

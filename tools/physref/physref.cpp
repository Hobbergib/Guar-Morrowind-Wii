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

#include <btBulletCollisionCommon.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "mwphysics/actor.hpp"
#include "mwphysics/collisiontype.hpp"
#include "mwphysics/movementsolver.hpp"
#include "mwphysics/physicssystem.hpp"

extern "C" {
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
        float tolerance = 0.5f; // units apart, at most
    };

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
            mShape = std::make_unique<btBvhTriangleMeshShape>(&mMesh, true);
            mStatic.setCollisionShape(mShape.get());
            mStatic.setUserPointer(&mObject);
            mWorld.addCollisionObject(&mStatic, MWPhysics::CollisionType_World,
                MWPhysics::CollisionType_Actor | MWPhysics::CollisionType_HeightMap
                    | MWPhysics::CollisionType_Projectile);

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

    bool run(const Scene& scene, bool verbose)
    {
        OpenMW omw(scene);
        Mover guar;
        mover_init(&guar, scene.feet, scene.half);
        if (scene.placed)
            mover_trace_down(&guar, 2000.0f, scene.tris.data(), int(scene.tris.size()));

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
                    PhysWorld world
                        = { scene.tris.data(), int(scene.tris.size()), scene.actors.data(), int(scene.actors.size()) };
                    mover_unstuck(&guar, movement, scene.tris.data(), int(scene.tris.size()));
                    mover_move_among(&guar, movement, kStep, &world);
                    step++;
                }
                compare("frame");
            }
        }
        bool ok = worst <= scene.tolerance && ground_disagree == 0;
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
        return out;
    }
}

int main(int argc, char** argv)
{
    bool verbose = false;
    const char* only = nullptr;
    for (int i = 1; i < argc; i++)
    {
        if (!std::strcmp(argv[i], "-v"))
            verbose = true;
        else if (!std::strcmp(argv[i], "--frames") && i + 1 < argc)
            s_frame_steps = std::atoi(argv[++i]);
        else
            only = argv[i];
    }
    int failed = 0, count = 0;
    for (const Scene& s : scenes())
    {
        if (only && s.name.find(only) == std::string::npos)
            continue;
        count++;
        if (!run(s, verbose))
            failed++;
    }
    std::printf("physref: %d of %d scenes agree with OpenMW\n", count - failed, count);
    return failed ? 1 : 0;
}

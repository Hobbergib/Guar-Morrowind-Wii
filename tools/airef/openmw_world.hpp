// The part of OpenMW its AI files (third_party/openmw/apps/openmw/
// mwmechanics) reach for, cut down to one actor in a made-up place
// (airef.cpp's Side). The compiler reads this before each of them, and it
// sets the include guards of the headers it stands in for (the Makefile
// makes empty files for those that aren't in third_party).
#ifndef GUAR_AIREF_OPENMW_WORLD_H
#define GUAR_AIREF_OPENMW_WORLD_H

// physref's stand-ins of the same names
#define OPENMW_MWBASE_ENVIRONMENT_H
#define OPENMW_MWWORLD_ESMSTORE_H
#define OPENMW_COMPONENTS_MISC_CONVERT_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <ostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <osg/Math>
#include <osg/Quat>
#include <osg/Vec2f>
#include <osg/Vec3>
#include <osg/Vec3f>

#include <components/debug/debuglog.hpp>
#include <components/detournavigator/flags.hpp>
#include <components/detournavigator/status.hpp>
#include <components/esm/refid.hpp>
#include <components/misc/rng.hpp>

#include "apps/openmw/mwmechanics/aistate.hpp"
#include "apps/openmw/mwmechanics/greetingstate.hpp"
#include "apps/openmw/mwmechanics/movement.hpp"
#include "apps/openmw/mwworld/movementdirection.hpp"

struct Side; // the actor and its place, as OpenMW's side of the comparison has them

namespace ESM
{
    // For the log.
    inline std::ostream& operator<<(std::ostream& s, const RefId& id)
    {
        return s << id.getRefIdString();
    }

    struct Position
    {
        float pos[3];
        float rot[3];
        osg::Vec3f asVec3() const { return osg::Vec3f(pos[0], pos[1], pos[2]); }
        osg::Vec3f asRotationVec3() const { return osg::Vec3f(rot[0], rot[1], rot[2]); }
    };

    struct RefNum
    {
        bool isSet() const { return false; }
        bool operator==(const RefNum&) const { return true; }
    };

    struct Pathgrid
    {
        struct Point
        {
            int32_t mX, mY, mZ;
        };
        struct Edge
        {
            size_t mV0, mV1;
        };
        using PointList = std::vector<Point>;
        PointList mPoints;
        std::vector<Edge> mEdges;
    };

    struct Door
    {
    };

    struct GameSetting
    {
        struct Value
        {
            float mFloat = 0.f;
            float getFloat() const { return mFloat; }
        };
        Value mValue;
    };

    struct Land
    {
        static constexpr int REAL_SIZE = 8192;
    };

    struct Cell
    {
        static constexpr int sSize = 8192;
        bool mExterior = false;
        int mX = 0, mY = 0;
        bool isExterior() const { return mExterior; }
        int getGridX() const { return mX; }
        int getGridY() const { return mY; }
    };

    struct CellVariant : Cell
    {
    };

    template <class F>
    auto visit(F&& f, const CellVariant& cell)
    {
        return f(static_cast<const Cell&>(cell));
    }

    // What AiWander writes into a save (components/esm3/aisequence.hpp).
    namespace AiSequence
    {
        struct AiPackage
        {
            virtual ~AiPackage() = default;
        };
        struct AiWander : AiPackage
        {
            struct
            {
                int16_t mDistance, mDuration;
                uint8_t mTimeOfDay, mIdle[8], mShouldRepeat;
            } mData;
            struct
            {
                float mRemainingDuration;
            } mDurationData;
            osg::Vec3f mInitialActorPosition;
            bool mStoredInitialActorPosition;
        };
        enum
        {
            Ai_Wander
        };
        struct AiPackageContainer
        {
            int mType;
            std::unique_ptr<AiPackage> mPackage;
        };
        struct AiSequence
        {
            std::vector<AiPackageContainer> mPackages;
        };
    }
}

namespace ESM4
{
    struct Cell : ESM::Cell
    {
    };
}

namespace Misc::Convert
{
    inline osg::Vec3f makeOsgVec3f(const ESM::Pathgrid::Point& p)
    {
        return osg::Vec3f(p.mX, p.mY, p.mZ);
    }
}

namespace Misc
{
    // components/misc/mathutil.hpp's and math.hpp's
    inline double normalizeAngle(double angle)
    {
        double fullTurns = angle / (2 * osg::PI) + 0.5;
        return (fullTurns - std::floor(fullTurns) - 0.5) * (2 * osg::PI);
    }
    inline osg::Vec3f getVectorToLine(const osg::Vec3f& position, const osg::Vec3f& a, const osg::Vec3f& b)
    {
        osg::Vec3f direction = b - a;
        direction.normalize();
        return (position - a) ^ direction;
    }
}

// No navigation mesh, as with [Navigator] enable = false.
namespace DetourNavigator
{
    enum class CollisionShapeType
    {
        Aabb
    };
    struct AgentBounds
    {
        CollisionShapeType mShapeType;
        osg::Vec3f mHalfExtents;
    };
    struct AreaCosts
    {
        float mWater = 1.0f, mDoor = 2.0f, mPathgrid = 1.0f, mGround = 1.0f;
    };
    struct Navigator
    {
        float getMaxNavmeshAreaRealRadius() const { return 1e9f; }
    };
    struct WriteFlags
    {
        Flags mValue;
    };
    inline std::ostream& operator<<(std::ostream& s, const WriteFlags& f)
    {
        return s << f.mValue;
    }
    template <class Out>
    Status findPath(const Navigator&, const AgentBounds&, const osg::Vec3f&, const osg::Vec3f&, Flags, const AreaCosts&,
        float, std::span<const osg::Vec3f>, Out)
    {
        return Status::NavMeshNotFound;
    }
    inline std::optional<osg::Vec3f> findRandomPointAroundCircle(
        const Navigator&, const AgentBounds&, const osg::Vec3f&, float, Flags, float (*)())
    {
        return std::nullopt;
    }
    inline std::optional<osg::Vec3f> raycast(
        const Navigator&, const AgentBounds&, const osg::Vec3f&, const osg::Vec3f&, Flags)
    {
        return std::nullopt;
    }
}

namespace Settings
{
    struct GameCategory
    {
        bool mSmoothMovement = false;
        bool mAllowActorsToFollowOverWaterSurface = true;
    };
    inline const GameCategory& game()
    {
        static const GameCategory settings;
        return settings;
    }
}

namespace MWWorld
{
    enum class DoorState
    {
        Idle,
        Opening,
        Closing
    };

    // A thing in the place: the actor (mSide) or one of its doors.
    struct LiveCellRefBase
    {
        Side* mSide = nullptr;
        ESM::Position mPosition{}, mPlaced{};
        bool mOpen = false, mEnabled = true;
        bool isDeleted() const { return false; }
        struct Data
        {
            const LiveCellRefBase* mRef;
            const ESM::Position& getPosition() const { return mRef->mPosition; }
        } mData{ this };
        LiveCellRefBase() = default;
        LiveCellRefBase(const LiveCellRefBase& o) { *this = o; }
        LiveCellRefBase& operator=(const LiveCellRefBase& o)
        {
            mSide = o.mSide;
            mPosition = o.mPosition;
            mPlaced = o.mPlaced;
            mOpen = o.mOpen;
            mEnabled = o.mEnabled;
            return *this;
        }
    };

    template <class T>
    struct LiveCellRef : LiveCellRefBase
    {
    };

    class Class;
    class CellStore;
    struct ContainerStore;

    struct BaseNode
    {
        const LiveCellRefBase* mRef;
        osg::Quat getAttitude() const { return osg::Quat(mRef->mPosition.rot[2], osg::Vec3f(0, 0, -1)); }
    };

    struct RefData
    {
        const LiveCellRefBase* mRef;
        BaseNode mNode{ mRef };
        explicit RefData(const LiveCellRefBase* ref)
            : mRef(ref)
        {
        }
        const ESM::Position& getPosition() const { return mRef->mPosition; }
        const BaseNode* getBaseNode() const { return &mNode; }
        bool isEnabled() const { return mRef->mEnabled; }
    };

    struct CellRef
    {
        const LiveCellRefBase* mRef;
        const ESM::Position& getPosition() const { return mRef->mPlaced; }
        ESM::RefId getRefId() const { return {}; }
        ESM::RefNum getRefNum() const { return {}; }
        bool getTeleport() const { return false; }
        ESM::RefId getTrap() const { return {}; }
        bool isLocked() const { return false; }
        ESM::RefId getKey() const { return {}; }
    };

    class Ptr
    {
    public:
        LiveCellRefBase* mRef = nullptr;
        Ptr() = default;
        Ptr(LiveCellRefBase* ref)
            : mRef(ref)
        {
        }
        bool isEmpty() const { return !mRef; }
        bool operator==(const Ptr&) const = default;
        LiveCellRefBase* getBase() const { return mRef; }
        RefData getRefData() const { return RefData(mRef); }
        CellRef getCellRef() const { return CellRef{ mRef }; }
        const Class& getClass() const;
        CellStore* getCell() const;
    };

    class ConstPtr : public Ptr
    {
    public:
        ConstPtr(const Ptr& ptr)
            : Ptr(ptr)
        {
        }
    };

    struct ContainerStore
    {
        Ptr search(const ESM::RefId&) const { return {}; }
    };
}

namespace MWMechanics
{
    enum class DrawState
    {
        Nothing
    };

    struct CreatureStats
    {
        enum Flag
        {
            Flag_ForceRun,
            Flag_ForceSneak,
            Flag_Run,
            Flag_Sneak,
            Flag_ForceJump
        };
        struct Health
        {
            float getCurrent() const { return 100.f; }
        };
        bool isDead() const { return false; }
        Health getHealth() const { return {}; }
        void setDrawState(DrawState) {}
        void setMovementFlag(Flag, bool) {}
        bool getMovementFlag(Flag) const { return false; }
    };

    struct CharacterController
    {
        MWWorld::MovementDirectionFlags getSupportedMovementDirections() const { return 15; }
    };

    MWWorld::Ptr getPlayer();
    bool canActorMoveByZAxis(const MWWorld::Ptr& actor);
    inline bool hasWaterWalking(const MWWorld::Ptr&)
    {
        return false;
    }
}

namespace MWWorld
{
    // What an actor is and can do: airef.cpp has them from its Side.
    class Class
    {
    public:
        MWMechanics::CreatureStats& getCreatureStats(const Ptr&) const;
        MWMechanics::Movement& getMovementSettings(const Ptr&) const;
        bool isMobile(const Ptr&) const { return true; }
        bool isPureWaterCreature(const Ptr&) const;
        bool isPureFlyingCreature(const Ptr&) const;
        bool canSwim(const Ptr&) const { return true; }
        bool canWalk(const Ptr&) const { return true; }
        bool isBipedal(const Ptr&) const;
        bool hasInventoryStore(const Ptr& ptr) const { return isBipedal(ptr); }
        float getCurrentSpeed(const Ptr&) const;
        float getMaxSpeed(const Ptr&) const;
        float getWalkSpeed(const Ptr& ptr) const { return getMaxSpeed(ptr); }
        float getRunSpeed(const Ptr& ptr) const { return getMaxSpeed(ptr); }
        float getSwimSpeed(const Ptr& ptr) const { return getMaxSpeed(ptr); }
        DoorState getDoorState(const Ptr&) const { return DoorState::Idle; }
        ContainerStore& getContainerStore(const Ptr&) const;
        std::string_view getName(const Ptr&) const { return "actor"; }
        void adjustPosition(const Ptr&, bool) const {}
    };

    class Cell : public ESM::CellVariant
    {
    };

    class CellStore
    {
    public:
        Side* mSide;
        Cell mCell;
        const Cell* getCell() const { return &mCell; }
        bool isExterior() const { return mCell.isExterior(); }
        template <class T, class Visitor>
        void forEachType(Visitor& visitor)
        {
            forEachDoor([&](LiveCellRef<ESM::Door>* door) { return visitor(Ptr(door)); });
        }

    private:
        template <class F>
        void forEachDoor(F&& f)
        {
            for (LiveCellRef<ESM::Door>& door : doors())
                if (!f(&door))
                    break;
        }
        std::vector<LiveCellRef<ESM::Door>>& doors();
    };

    class ESMStore
    {
    public:
        struct Pathgrids
        {
            const ESM::Pathgrid* search(const Cell&) const;
        };
        struct Settings
        {
            const ESM::GameSetting* find(std::string_view name) const;
        };
        template <class T>
        auto get() const
        {
            if constexpr (std::is_same_v<T, ESM::Pathgrid>)
                return Pathgrids{};
            else
                return Settings{};
        }
    };

    struct DateTimeManager
    {
        float getGameTimeScale() const { return 30.f; }
    };

    struct WorldModel
    {
        Ptr getPtr(const ESM::RefNum&) const { return {}; }
        void registerPtr(const Ptr&) {}
    };
}

namespace MWPhysics
{
    enum
    {
        CollisionType_World = 1,
        CollisionType_Door = 2,
        CollisionType_Actor = 4,
        CollisionType_HeightMap = 8
    };
    struct RayCastingResult
    {
        bool mHit;
    };
    struct RayCastingInterface
    {
        RayCastingResult castRay(const osg::Vec3f& from, const osg::Vec3f& to, int mask) const;
        RayCastingResult castRay(const osg::Vec3f& from, const osg::Vec3f& to,
            std::initializer_list<MWWorld::Ptr> /*ignore*/, std::initializer_list<MWWorld::Ptr> /*targets*/,
            int mask) const
        {
            return castRay(from, to, mask);
        }
    };
}

namespace MWBase
{
    struct World
    {
        Misc::Rng::Generator& getPrng();
        const MWWorld::DateTimeManager* getTimeManager() const
        {
            static const MWWorld::DateTimeManager time;
            return &time;
        }
        const MWWorld::ESMStore& getStore() const
        {
            static const MWWorld::ESMStore store;
            return store;
        }
        const DetourNavigator::Navigator* getNavigator() const
        {
            static const DetourNavigator::Navigator navigator;
            return &navigator;
        }
        const MWPhysics::RayCastingInterface* getRayCasting() const
        {
            static const MWPhysics::RayCastingInterface rays;
            return &rays;
        }
        DetourNavigator::AgentBounds getPathfindingAgentBounds(const MWWorld::Ptr& actor) const;
        osg::Vec3f getHalfExtents(const MWWorld::Ptr& actor) const;
        bool isAreaOccupiedByOtherActor(const MWWorld::Ptr& actor, const osg::Vec3f& position) const;
        float getDistToNearestRayHit(
            const osg::Vec3f& from, const osg::Vec3f& dir, float maxDist, bool includeWater = false) const;
        bool isUnderwater(const MWWorld::CellStore* cell, const osg::Vec3f& pos) const;
        float getMaxActivationDistance() const;
        bool hasCollisionWithDoor(const MWWorld::Ptr&, const osg::Vec3f&, const osg::Vec3f&) const { return false; }
        MWWorld::Ptr searchPtr(const ESM::RefId&, bool) const { return {}; }
        template <class Path>
        void updateActorPath(const MWWorld::Ptr&, const Path&, const DetourNavigator::AgentBounds&, const osg::Vec3f&,
            const osg::Vec3f&) const
        {
        }
        void removeActorPath(const MWWorld::Ptr&) const {}
        void moveObject(const MWWorld::Ptr&, const osg::Vec3f&) const {}
    };

    struct MechanicsManager
    {
        MWMechanics::GreetingState getGreetingState(const MWWorld::Ptr&) const
        {
            return MWMechanics::GreetingState::None;
        }
        bool playAnimationGroup(const MWWorld::Ptr&, std::string_view group, int mode, uint32_t number);
        bool checkAnimationPlaying(const MWWorld::Ptr&, std::string_view group) const;
        bool checkScriptedAnimationPlaying(const MWWorld::Ptr&) const { return false; }
        bool isAnyActorInRange(const osg::Vec3f&, float) const { return false; }
    };

    struct LuaManager
    {
        void objectActivated(const MWWorld::Ptr&, const MWWorld::Ptr&) const {}
    };

    class Environment
    {
    public:
        static Environment& get()
        {
            static Environment environment;
            return environment;
        }
        World* getWorld() const
        {
            static World world;
            return &world;
        }
        MechanicsManager* getMechanicsManager() const
        {
            static MechanicsManager mechanics;
            return &mechanics;
        }
        const MWWorld::ESMStore* getESMStore() const { return &getWorld()->getStore(); }
        LuaManager* getLuaManager() const
        {
            static LuaManager lua;
            return &lua;
        }
        MWWorld::WorldModel* getWorldModel() const
        {
            static MWWorld::WorldModel model;
            return &model;
        }
        float getFrameDuration() const;
    };
}

#endif

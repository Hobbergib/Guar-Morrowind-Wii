// The part of OpenMW its AI files (third_party/openmw/apps/openmw/
// mwmechanics) reach for, cut down to one actor in a made-up place, and one
// it may follow (airef.cpp's Side). The compiler reads this before each of them, and it
// sets the include guards of the headers it stands in for (the Makefile
// makes empty files for those that aren't in third_party).
#ifndef GUAR_AIREF_OPENMW_WORLD_H
#define GUAR_AIREF_OPENMW_WORLD_H

// physref's stand-ins of the same names
#define OPENMW_MWBASE_ENVIRONMENT_H
#define OPENMW_MWWORLD_ESMSTORE_H
#define GAME_MWWORLD_PTR_H            // OpenMW's own, which tools/itemref uses
#define GAME_MWWORLD_CONTAINERSTORE_H // likewise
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

namespace MWMechanics
{
    class AiSequence;
}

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
        int mIndex = 0;
        bool isSet() const { return mIndex != 0; }
        bool operator==(const RefNum&) const = default;
    };
    struct ActorIdConverter
    {
        void convert(RefNum&, int) {}
    };

    struct ExteriorCellLocation
    {
        int mX = 0, mY = 0;
        bool mExterior = true;
        bool operator==(const ExteriorCellLocation&) const = default;
    };
    inline ExteriorCellLocation positionToExteriorCellLocation(float x, float y)
    {
        return { int(std::floor(x / 8192.f)), int(std::floor(y / 8192.f)) };
    }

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
            int getInteger() const { return int(mFloat); }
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
        std::string mName;
        const Pathgrid* mGrid = nullptr;
        std::string_view getNameId() const { return mName; }
        RefId getWorldSpace() const { return RefId::stringRefId(mName); }
        ExteriorCellLocation getExteriorCellLocation() const { return { mX, mY, mExterior }; }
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

    // What a record says an actor does (components/esm3/aipackage.hpp).
    enum AiPackageType
    {
        AI_Wander,
        AI_Travel,
        AI_Follow,
        AI_Escort,
        AI_Activate
    };
    struct IdString : std::string
    {
        std::string_view toStringView() const { return *this; }
    };
    struct AIWander
    {
        int16_t mDistance, mDuration;
        uint8_t mTimeOfDay, mIdle[8], mShouldRepeat;
    };
    struct AITravel
    {
        float mX, mY, mZ;
        uint8_t mShouldRepeat;
    };
    struct AITarget
    {
        float mX, mY, mZ;
        int16_t mDuration;
        IdString mId;
        uint8_t mShouldRepeat;
    };
    struct AIActivate
    {
        IdString mName;
        uint8_t mShouldRepeat;
    };
    struct AIPackage
    {
        AiPackageType mType;
        AIWander mWander;
        AITravel mTravel;
        AITarget mTarget;
        AIActivate mActivate;
        std::string mCellName;
    };
    struct AIPackageList
    {
        std::vector<AIPackage> mList;
    };

    // What the packages write into a save (components/esm3/aisequence.hpp).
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
        struct AiTravel : AiPackage
        {
            struct
            {
                float mX, mY, mZ;
            } mData;
            bool mHidden, mRepeat;
        };
        struct AiEscort : AiPackage
        {
            struct
            {
                float mX, mY, mZ;
                int16_t mDuration;
            } mData;
            RefNum mTargetActor;
            RefId mTargetId;
            std::string mCellId;
            float mRemainingDuration;
            bool mRepeat;
        };
        struct AiFollow : AiEscort
        {
            bool mAlwaysFollow, mCommanded, mActive;
        };
        struct AiActivate : AiPackage
        {
            RefId mTargetId;
            bool mRepeat;
        };
        struct AiCombat : AiPackage
        {
        };
        struct AiPursue : AiPackage
        {
        };
        enum
        {
            Ai_Wander,
            Ai_Travel,
            Ai_Escort,
            Ai_Follow,
            Ai_Activate,
            Ai_Combat,
            Ai_Pursue
        };
        struct AiPackageContainer
        {
            int mType;
            std::unique_ptr<AiPackage> mPackage;
        };
        struct AiSequence
        {
            std::vector<AiPackageContainer> mPackages;
            ActorIdConverter* mActorIdConverter = nullptr;
            int mLastAiPackage = -1;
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

    // A thing in the place: the actor, whom it follows, another who follows
    // them, or a door.
    struct LiveCellRefBase
    {
        Side* mSide = nullptr;
        ESM::Position mPosition{}, mPlaced{};
        int mNumber = 0; // its RefNum
        bool mOpen = false, mEnabled = true;
        bool mLocked = false, mTeleport = false; // a door
        int mTurning = 0; // frames it still does
        bool mNpc = false; // someone else, and half the depth of their box
        float mHalf = 0.f;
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
            mNumber = o.mNumber;
            mOpen = o.mOpen;
            mEnabled = o.mEnabled;
            mLocked = o.mLocked;
            mTeleport = o.mTeleport;
            mTurning = o.mTurning;
            mNpc = o.mNpc;
            mHalf = o.mHalf;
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
        ESM::RefNum getRefNum() const { return { mRef->mNumber }; }
        int getCount() const { return 1; }
        bool getTeleport() const { return mRef->mTeleport; }
        ESM::RefId getTrap() const { return {}; }
        bool isLocked() const { return mRef->mLocked; }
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

    enum class AiSetting
    {
        Hello
    };

    struct CreatureStats
    {
        struct Setting
        {
            int mValue;
            int getModified() const { return mValue; }
        };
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
        bool mRun = false;
        int mHello = 0;
        Setting getAiSetting(AiSetting) const { return { mHello }; }
        bool isParalyzed() const { return false; }
        bool isDead() const { return false; }
        Health getHealth() const { return {}; }
        void setDrawState(DrawState) {}
        void setMovementFlag(Flag flag, bool value)
        {
            if (flag == Flag_Run)
                mRun = value;
        }
        bool getMovementFlag(Flag flag) const { return flag == Flag_Run && mRun; }
        void resetFriendlyHits() {}
        AiSequence& getAiSequence();
        const AiSequence& getAiSequence() const { return const_cast<CreatureStats*>(this)->getAiSequence(); }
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
        bool mNpc;

    public:
        explicit Class(bool npc)
            : mNpc(npc)
        {
        }
        MWMechanics::CreatureStats& getCreatureStats(const Ptr&) const;
        MWMechanics::Movement& getMovementSettings(const Ptr&) const;
        bool isActor() const { return true; }
        bool isMobile(const Ptr&) const { return true; }
        bool isNpc() const { return mNpc; }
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
        DoorState getDoorState(const Ptr& door) const
        {
            return door.mRef->mTurning ? DoorState::Opening : DoorState::Idle;
        }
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
        int mIndex = 0;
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
        Ptr getPtr(const ESM::RefNum&) const; // whom it follows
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
        bool hasCollisionWithDoor(const MWWorld::Ptr& door, const osg::Vec3f& from, const osg::Vec3f& to) const;
        MWWorld::Ptr searchPtr(const ESM::RefId& id, bool) const;
        bool getLOS(const MWWorld::Ptr& actor, const MWWorld::Ptr& target) const;
        bool isSwimming(const MWWorld::Ptr&) const;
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
        MWMechanics::GreetingState getGreetingState(const MWWorld::Ptr&) const;
        bool awarenessCheck(const MWWorld::Ptr&, const MWWorld::Ptr&) const { return true; } // nobody sneaks
        bool playAnimationGroup(const MWWorld::Ptr&, std::string_view group, int mode, uint32_t number);
        bool checkAnimationPlaying(const MWWorld::Ptr&, std::string_view group) const;
        bool checkScriptedAnimationPlaying(const MWWorld::Ptr&) const { return false; }
        bool isAnyActorInRange(const osg::Vec3f&, float) const { return false; }
        std::vector<MWWorld::Ptr> getActorsSidingWith(const MWWorld::Ptr&) const { return {}; }
        std::map<int, MWWorld::Ptr> getActorsFollowingByIndex(const MWWorld::Ptr&) const;
        void getActorsInRange(const osg::Vec3f&, float, std::vector<MWWorld::Ptr>& out) const;
    };

    struct DialogueManager
    {
        bool say(const MWWorld::Ptr&, const ESM::RefId&) const { return true; }
    };

    struct LuaManager
    {
        void objectActivated(const MWWorld::Ptr& door, const MWWorld::Ptr&) const { door.mRef->mOpen = true; }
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
        const DialogueManager* getDialogueManager() const
        {
            static const DialogueManager dialogue;
            return &dialogue;
        }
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

// For actors_greeting.cpp: of apps/openmw/mwmechanics' Actor and Actors what
// greeting the player takes.
namespace MWMechanics
{
    class Actor
    {
    public:
        int getGreetingTimer() const { return mGreetingTimer; }
        void setGreetingTimer(int timer) { mGreetingTimer = timer; }
        float getAngleToPlayer() const { return mTargetAngleRadians; }
        void setAngleToPlayer(float angle) { mTargetAngleRadians = angle; }
        GreetingState getGreetingState() const { return mGreetingState; }
        void setGreetingState(GreetingState state) { mGreetingState = state; }
        bool isTurningToPlayer() const { return mIsTurningToPlayer; }
        void setTurningToPlayer(bool turning) { mIsTurningToPlayer = turning; }

    private:
        int mGreetingTimer{ 0 };
        float mTargetAngleRadians{ 0.f };
        GreetingState mGreetingState{ GreetingState::None };
        bool mIsTurningToPlayer{ false };
    };

    class Actors
    {
    public:
        void updateGreetingState(const MWWorld::Ptr& actor, Actor& actorState, bool turnOnly);
        void turnActorToFacePlayer(const MWWorld::Ptr& actor, Actor& actorState, const osg::Vec3f& dir) const;
        bool playAnimationGroup(const MWWorld::Ptr& ptr, std::string_view group, int mode, uint32_t number) const;
        bool checkAnimationPlaying(const MWWorld::Ptr& ptr, std::string_view group) const
        {
            return MWBase::Environment::get().getMechanicsManager()->checkAnimationPlaying(ptr, group);
        }
    };

    inline bool isTargetMagicallyHidden(const MWWorld::Ptr&)
    {
        return false;
    }
    MWWorld::Ptr getPlayer();
}

#endif

// airef - Guar's actors against OpenMW's, step by step, on the PC.
//
// Each place is made up from a seed: a path grid, things to walk into, doors,
// water, other actors, and an actor with its kind, speed and AI packages. Two
// copies of the actor live there: one is told what to do by OpenMW's own
// AiSequence (third_party/openmw/apps/openmw/mwmechanics, unchanged, in the
// stand-in world of openmw_world.hpp), the other by Guar's (source/ai/
// sequence.c). Both are moved by the same code (Guar's character states and a
// simple walk among circles), at 60 steps a second, and roll the same random
// numbers; after every step both must stand in the same place, turned the
// same way, having rolled as often. Prints how much the actors did, so that
// it's seen what was compared; with -v, each place.
//
// Half of the runs have one wandering package, as nearly everyone in the game
// has. The others (errands) have up to four of any kind one after another,
// someone to follow or lead who walks about and now and then isn't there,
// others who follow them too, a cell next door with a path grid of its own,
// doors that open, some of them into the actor, and scripts that give them
// something else to do. In all of them the player walks about, and most
// actors greet them.
//
// --every SECONDS: Guar's actors think only that often, as far ones do in the
// game; then what's compared is how much each kind does.
//
// --cases FILE: places from a file instead (the real game's, say): lines of
//   grid N M corner_x corner_y      then N lines "x y z", M lines "from to"
//   actor x y z yaw speed half_x half_y half_z biped distance hours i2 .. i9
// each actor in the grid before it.
//
// Exit status: 0 if every pair agreed all the way, 1 if not.

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>

#include "apps/openmw/mwmechanics/aiavoiddoor.hpp"
#include "apps/openmw/mwmechanics/aiescort.hpp"
#include "apps/openmw/mwmechanics/aifollow.hpp"
#include "apps/openmw/mwmechanics/aisequence.hpp"
#include "apps/openmw/mwmechanics/aitravel.hpp"
#include "apps/openmw/mwmechanics/aiwander.hpp"

extern "C" {
#include "ai/sequence.h"
#include "scene/character.h"
#include "setmaker.h"
}

namespace
{
    constexpr float kFrame = 1.0f / 60.0f;
    constexpr float kActivate = 192.0f; // iMaxActivateDist
    constexpr float kIdleChance = 0.75f; // fIdleChanceMultiplier
    constexpr float kTolerance = 0.02f; // units (a step is 2 or 3), or 100ths of a radian
    // The game's iGreetDistanceMultiplier, iGreetDuration and fGreetDistanceReset.
    constexpr float kGreetDistance = 6.0f, kGreetDuration = 4.0f, kGreetReset = 512.0f;
    // The settings' default actor pathfind half extents, for outside.
    const osg::Vec3f kOutsideAgent(29.27999496459961f, 28.479997634887695f, 66.5f);

    struct Circle
    {
        float x, y, radius;
    };

    // Grids stay where they are for good: OpenMW keeps what it works out
    // about one by its address (AiPackage::getPathGridGraph).
    ESM::Pathgrid* new_grid()
    {
        static std::vector<std::unique_ptr<ESM::Pathgrid>> all;
        all.push_back(std::make_unique<ESM::Pathgrid>());
        return all.back().get();
    }

    using Door = MWWorld::LiveCellRef<ESM::Door>;

    // One cell: its path grid, OpenMW's and Guar's.
    struct Square
    {
        ESM::Pathgrid* grid = new_grid();
        std::vector<GridPoint> points;
        std::vector<uint16_t> links;
        PathGrid guar{};
        bool has_grid = false;
        int x = 0, y = 0; // outside: which it is
        std::vector<Door> doors; // as they begin
    };

    // Whom the actor follows or leads: they walk about, stop, turn up
    // elsewhere, and aren't there for a while.
    struct Wanderer
    {
        std::mt19937 g;
        V3 at, middle, to;
        float speed = 150.0f, spread = 0.0f, slope = 0.0f;
        int wait = 0, away = 0;
        bool present = true;
        bool stays = false; // it's always there, and walks everywhere it goes

        void step()
        {
            auto real = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(g); };
            if (away > 0 && --away == 0)
                present = true;
            if (wait > 0 && --wait > 0)
                return;
            const float x = to.x - at.x, y = to.y - at.y, left = std::hypot(x, y);
            if (left > speed * kFrame)
            {
                at.x += x / left * speed * kFrame;
                at.y += y / left * speed * kFrame;
                at.z = middle.z + slope * (at.x - middle.x);
                return;
            }
            to = { middle.x + real(-spread, spread), middle.y + real(-spread, spread), 0.0f };
            speed = real(60.0f, 420.0f);
            const int what = int(real(0.0f, 10.0f));
            wait = what < 5 ? 0 : int(real(30.0f, 1200.0f));
            if (stays)
                return;
            if (what == 9)
                at = { to.x, to.y, middle.z + slope * (to.x - middle.x) };
            if (what == 8)
            {
                present = false;
                away = int(real(60.0f, 600.0f));
            }
        }
    };

    const char* const kOther = "Someone";
    const char* const kNobody = "Nobody";
    const char* const kHere = "A Place";
    const char* const kElsewhere = "Another Place";

    struct Place
    {
        Square squares[2]; // the second: outside, the cell to the east
        bool two = false, outside = false;
        std::vector<Circle> things, actors;
        float slope = 0.0f, water = -FLT_MAX;
        // the actor
        V3 start{};
        float yaw = 0.0f;
        V3 half{ 29.0f, 29.0f, 66.5f };
        CharacterKind kind{};
        bool swims = false; // it's in water where it begins
        bool only_swims = false;
        std::vector<AiPackage> packages;
        std::map<int, AiPackage> given; // by a script, at a frame
        std::map<int, int> slams; // at a frame, a door of its cell's hits it and turns for so many
        uint32_t seed = 1;
        uint16_t idles = 0; // what its animations have
        Wanderer other;
        bool other_npc = true;
        float other_half = 0.0f;
        std::vector<std::pair<bool, float>> before, after; // who else follows them: a person, half its depth
        Wanderer player;
        int hello = 0; // its Hello setting: from how far it greets them

        float ground(float x, float) const { return start.z + slope * (x - start.x); }
        int square_at(float x) const { return two && x >= float((squares[0].x + 1) * 8192); }
        bool in_circle(const std::vector<Circle>& circles, float x, float y) const
        {
            for (const Circle& c : circles)
                if ((x - c.x) * (x - c.x) + (y - c.y) * (y - c.y) < c.radius * c.radius)
                    return true;
            return false;
        }
        static bool in_door(const Door& d, float x, float y)
        {
            return !d.mOpen && std::hypot(x - d.mPosition.pos[0], y - d.mPosition.pos[1]) < 20.0f;
        }
        static bool in_doors(const std::vector<Door>* doors, float x, float y)
        {
            for (int i = 0; i < 2; i++)
                for (const Door& d : doors[i])
                    if (in_door(d, x, y))
                        return true;
            return false;
        }
        // Every 8 units along the line: in a thing, or a door, or an actor or
        // the ground.
        bool blocked(const std::vector<Door>* doors, V3 a, V3 b, AiRay ray) const
        {
            float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
            int n = 1 + int(std::sqrt(dx * dx + dy * dy + dz * dz) / 8.0f);
            for (int i = 0; i <= n; i++)
            {
                float f = float(i) / float(n), x = a.x + dx * f, y = a.y + dy * f, z = a.z + dz * f;
                if (in_circle(things, x, y))
                    return true;
                if (ray == AI_RAY_THINGS)
                    continue;
                if (in_doors(doors, x, y))
                    return true;
                if (ray == AI_RAY_ALL
                    && (in_circle(actors, x, y) || (!swims && !kind.flies && z < ground(x, y) - 1.0f)))
                    return true;
            }
            return false;
        }
        static bool door_between(const Door& d, V3 a, V3 b)
        {
            int n = 1 + int(std::hypot(b.x - a.x, b.y - a.y) / 8.0f);
            for (int i = 0; i <= n; i++)
            {
                float f = float(i) / float(n);
                if (in_door(d, a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f))
                    return true;
            }
            return false;
        }
        bool occupied(V3 p, float radius) const
        {
            for (const Circle& c : actors)
                if (std::hypot(p.x - c.x, p.y - c.y) < c.radius + radius)
                    return true;
            return false;
        }
        osg::Vec3f agent() const
        {
            return outside ? kOutsideAgent : osg::Vec3f(half.x, half.y, half.z);
        }
    };

    SetFile s_file;
    AnimSet s_set;

    // The groups both copies' actors have: walking either way, turning, and
    // the idles the place gives them.
    void make_set(uint16_t idles)
    {
        maker_begin(&s_file);
        maker_group(&s_file, "idle", 4.0f, 0.0f, 4.0f, 0.0f, 0.0f); // no sway: OpenMW's begins where it's first asked
        maker_group(&s_file, "walkforward", 1.0f, 0.0f, 1.0f, 0.0f, 100.0f);
        maker_group(&s_file, "runforward", 1.0f, 0.0f, 1.0f, 0.0f, 250.0f);
        maker_group(&s_file, "turnleft", 1.0f, 0.0f, 1.0f, 0.0f, 0.0f);
        maker_group(&s_file, "turnright", 1.0f, 0.0f, 1.0f, 0.0f, 0.0f);
        for (int i = 2; i <= 9; i++)
            if (idles & (1u << i))
            {
                char name[8];
                snprintf(name, sizeof name, "idle%d", i);
                maker_group(&s_file, name, 0.4f * float(i), 0.0f, 0.4f * float(i), 0.0f, 0.0f);
            }
        if (!animset_parse(&s_set, reinterpret_cast<const uint8_t*>(&s_file), sizeof s_file))
            abort();
    }

    // One copy's body, and its doors: what isn't the AI's.
    struct Body
    {
        const Place* place;
        V3 at;
        float yaw, pitch = 0.0f;
        Character character;
        std::vector<Door> doors[2];

        explicit Body(const Place& p)
            : place(&p)
            , at(p.start)
            , yaw(p.yaw)
            , doors{ p.squares[0].doors, p.squares[1].doors }
        {
            character_init(&character, &s_set);
        }
        float max_speed(bool run) const
        {
            return character_max_speed(&character, &place->kind, run, place->swims, true);
        }

        // tilt: as World::rotateObject adds it to an actor's.
        void step(const CharacterAsk& ask, float tilt, float dt = kFrame)
        {
            float v[2];
            yaw = float(Misc::normalizeAngle(yaw + ask.turn));
            pitch = std::clamp(pitch + tilt, -osg::PI_2f, osg::PI_2f);
            character_step(&character, &s_set, &place->kind, &ask, place->swims, true, dt, v);
            const bool by_z = place->swims || place->kind.flies;
            // As physics/mover.h's mover_steer: up and down, then round.
            const float tilted = by_z ? pitch : 0.0f, ahead = v[1] * std::cos(tilted);
            float s = std::sin(yaw), c = std::cos(yaw);
            // A long step stops where short ones would.
            const int parts = std::max(1, int(dt / kFrame + 0.5f));
            dt /= float(parts);
            for (int i = 0; i < parts; i++)
            {
                float x = at.x + (v[0] * c + ahead * s) * dt, y = at.y + (ahead * c - v[0] * s) * dt;
                if (place->in_circle(place->things, x, y) || place->in_circle(place->actors, x, y)
                    || Place::in_doors(doors, x, y))
                    return;
                at.x = x;
                at.y = y;
                at.z = by_z ? at.z - v[1] * std::sin(tilted) * dt : place->ground(x, y);
            }
        }
        // A door starts turning, into the actor; the frames it still does.
        int slam(int frame)
        {
            const auto found = place->slams.find(frame);
            const int square = place->square_at(at.x);
            if (found == place->slams.end() || doors[square].empty())
                return -1;
            const size_t door = size_t(frame) % doors[square].size();
            doors[square][door].mTurning = found->second;
            return int(door);
        }
        void turn_doors()
        {
            for (auto& square : doors)
                for (Door& d : square)
                    d.mTurning -= d.mTurning > 0;
        }
        // Something moved it up or down: it has to look for its way back.
        void shift(float by)
        {
            if (place->swims || place->kind.flies)
                at.z += by;
        }
    };
}

// OpenMW's copy, as its AI's stand-in world finds it.
struct Side
{
    Body body;
    MWWorld::LiveCellRefBase ref, player, other;
    std::vector<MWWorld::LiveCellRefBase> followers;
    MWWorld::CellStore cells[2];
    MWMechanics::Movement movement;
    MWMechanics::CreatureStats stats;
    MWMechanics::AiSequence sequence;
    MWMechanics::Actor actor;
    float hello_timer = 0.0f; // Actors::mTimerUpdateHello

    explicit Side(const Place& p)
        : body(p)
    {
        ref.mSide = player.mSide = other.mSide = this;
        ref.mNpc = !p.kind.creature;
        ref.mHalf = p.half.y;
        stats.mHello = p.hello;
        other.mNumber = 1;
        other.mNpc = p.other_npc;
        other.mHalf = p.other_half;
        for (const auto* list : { &p.before, &p.after })
            for (const auto& [npc, half] : *list)
            {
                followers.emplace_back();
                followers.back().mSide = this;
                followers.back().mNpc = npc;
                followers.back().mHalf = half;
            }
        for (int i = 0; i < 2; i++)
        {
            cells[i].mSide = this;
            cells[i].mIndex = i;
            cells[i].mCell.mExterior = p.outside;
            cells[i].mCell.mX = p.squares[i].x;
            cells[i].mCell.mY = p.squares[i].y;
            cells[i].mCell.mName = p.outside ? "" : kHere;
            cells[i].mCell.mGrid = p.squares[i].has_grid ? p.squares[i].grid : nullptr;
        }
        for (auto& doors : body.doors)
            for (Door& d : doors)
                d.mSide = this;
        put();
    }
    void put()
    {
        const V3 at = body.at, o = body.place->other.at, u = body.place->player.at;
        player.mPosition = ESM::Position{ { u.x, u.y, u.z }, {} };
        ref.mPosition = ESM::Position{ { at.x, at.y, at.z }, { body.pitch, 0.0f, body.yaw } };
        other.mEnabled = body.place->other.present;
        other.mPosition = ESM::Position{ { other.mEnabled ? o.x : 1e7f, o.y, o.z }, {} };
    }
};

namespace
{
    Side* s_side; // the one OpenMW's code runs for
    long s_idles; // its packages asked for: greeting does every frame till it has one
    Misc::Rng::Generator s_prng;

    V3 v3(const osg::Vec3f& v)
    {
        return { v.x(), v.y(), v.z() };
    }
}

namespace MWWorld
{
    const Class& Ptr::getClass() const
    {
        static const Class person(true), creature(false);
        return mRef->mNpc ? person : creature;
    }
    // The player stands in the middle of the 3x3.
    CellStore* Ptr::getCell() const
    {
        Side& side = *mRef->mSide;
        return &side.cells[mRef == &side.player ? 0 : side.body.place->square_at(mRef->mPosition.pos[0])];
    }
    std::vector<LiveCellRef<ESM::Door>>& CellStore::doors()
    {
        return mSide->body.doors[mIndex];
    }
    MWMechanics::CreatureStats& Class::getCreatureStats(const Ptr& p) const
    {
        return p.mRef->mSide->stats;
    }
    MWMechanics::Movement& Class::getMovementSettings(const Ptr& p) const
    {
        return p.mRef->mSide->movement;
    }
    bool Class::isPureWaterCreature(const Ptr& p) const
    {
        return p.mRef->mSide->body.place->only_swims;
    }
    bool Class::isPureFlyingCreature(const Ptr& p) const
    {
        return p.mRef->mSide->body.place->kind.flies;
    }
    bool Class::isBipedal(const Ptr& p) const
    {
        return p.mRef->mSide->body.place->kind.biped;
    }
    float Class::getMaxSpeed(const Ptr& p) const
    {
        return p.mRef->mSide->body.max_speed(p.mRef->mSide->stats.mRun);
    }
    float Class::getCurrentSpeed(const Ptr& p) const
    {
        return getMaxSpeed(p) * character_effort(&p.mRef->mSide->body.character);
    }
    ContainerStore& Class::getContainerStore(const Ptr&) const
    {
        static ContainerStore store;
        return store;
    }
    const ESM::Pathgrid* ESMStore::Pathgrids::search(const Cell& cell) const
    {
        return cell.mGrid;
    }
    const ESM::GameSetting* ESMStore::Settings::find(std::string_view name) const
    {
        static const std::map<std::string_view, ESM::GameSetting> settings{
            { "fIdleChanceMultiplier", { { kIdleChance } } },
            { "iGreetDistanceMultiplier", { { kGreetDistance } } },
            { "iGreetDuration", { { kGreetDuration } } },
            { "fGreetDistanceReset", { { kGreetReset } } },
        };
        return &settings.at(name);
    }
    Ptr WorldModel::getPtr(const ESM::RefNum& number) const
    {
        return number.mIndex == 1 ? Ptr(&s_side->other) : Ptr();
    }
}

namespace MWPhysics
{
    RayCastingResult RayCastingInterface::castRay(const osg::Vec3f& from, const osg::Vec3f& to, int mask) const
    {
        const AiRay ray = mask & CollisionType_Actor ? AI_RAY_ALL
            : mask & CollisionType_Door              ? AI_RAY_DOORS
                                                     : AI_RAY_THINGS;
        return { s_side->body.place->blocked(s_side->body.doors, v3(from), v3(to), ray) };
    }
}

namespace MWMechanics
{
    MWWorld::Ptr getPlayer()
    {
        return MWWorld::Ptr(&s_side->player);
    }
    AiSequence& CreatureStats::getAiSequence()
    {
        return s_side->sequence;
    }
    bool Actors::playAnimationGroup(const MWWorld::Ptr& p, std::string_view group, int, uint32_t) const
    {
        return character_play_idle(
            &p.mRef->mSide->body.character, &s_set, AnimGroupId(ANIM_IDLE2 + (group[4] - '0') - 2));
    }
    bool canActorMoveByZAxis(const MWWorld::Ptr& p)
    {
        const Place& place = *p.mRef->mSide->body.place;
        return place.swims || place.kind.flies;
    }
}

namespace MWBase
{
    Misc::Rng::Generator& World::getPrng()
    {
        return s_prng;
    }
    DetourNavigator::AgentBounds World::getPathfindingAgentBounds(const MWWorld::Ptr& p) const
    {
        return { DetourNavigator::CollisionShapeType::Aabb, p.mRef->mSide->body.place->agent() };
    }
    osg::Vec3f World::getHalfExtents(const MWWorld::Ptr& p) const
    {
        if (p.mRef != &p.mRef->mSide->ref)
            return osg::Vec3f(p.mRef->mHalf, p.mRef->mHalf, p.mRef->mHalf);
        const V3 h = p.mRef->mSide->body.place->half;
        return osg::Vec3f(h.x, h.y, h.z);
    }
    bool World::isAreaOccupiedByOtherActor(const MWWorld::Ptr& p, const osg::Vec3f& position) const
    {
        const osg::Vec3f h = getPathfindingAgentBounds(p).mHalfExtents;
        return p.mRef->mSide->body.place->occupied(v3(position), 2 * std::max(h.x(), std::max(h.y(), h.z())));
    }
    float World::getDistToNearestRayHit(
        const osg::Vec3f& from, const osg::Vec3f& dir, float maxDist, bool includeWater) const
    {
        const Place& p = *s_side->body.place;
        float left = maxDist, ground = p.ground(from.x(), from.y());
        if (ground <= from.z())
            left = std::min(left, from.z() - ground);
        if (includeWater && p.water <= from.z())
            left = std::min(left, from.z() - p.water);
        return left;
    }
    bool World::isUnderwater(const MWWorld::CellStore*, const osg::Vec3f& pos) const
    {
        return pos.z() < s_side->body.place->water;
    }
    bool World::isSwimming(const MWWorld::Ptr&) const
    {
        return s_side->body.place->swims;
    }
    float World::getMaxActivationDistance() const
    {
        return kActivate;
    }
    bool World::hasCollisionWithDoor(const MWWorld::Ptr& door, const osg::Vec3f& from, const osg::Vec3f& to) const
    {
        return Place::door_between(*static_cast<Door*>(door.mRef), v3(from), v3(to));
    }
    void MechanicsManager::getActorsInRange(const osg::Vec3f&, float, std::vector<MWWorld::Ptr>& out) const
    {
        out.assign({ MWWorld::Ptr(&s_side->player), MWWorld::Ptr(&s_side->ref) });
    }
    MWWorld::Ptr World::searchPtr(const ESM::RefId& id, bool) const
    {
        return id == kOther ? MWWorld::Ptr(&s_side->other) : MWWorld::Ptr();
    }
    bool World::getLOS(const MWWorld::Ptr& actor, const MWWorld::Ptr& target) const
    {
        const Body& body = s_side->body;
        return !body.place->blocked(body.doors, v3(actor.getRefData().getPosition().asVec3()),
            v3(target.getRefData().getPosition().asVec3()), AI_RAY_DOORS);
    }
    MWMechanics::GreetingState MechanicsManager::getGreetingState(const MWWorld::Ptr&) const
    {
        return s_side->actor.getGreetingState();
    }
    // Those before the actor, itself, and those after.
    std::map<int, MWWorld::Ptr> MechanicsManager::getActorsFollowingByIndex(const MWWorld::Ptr&) const
    {
        std::map<int, MWWorld::Ptr> all;
        int own = 0;
        for (const auto& package : s_side->sequence)
            if (const auto* follow = dynamic_cast<const MWMechanics::AiFollow*>(package.get()))
            {
                own = follow->getFollowIndex();
                break;
            }
        all[own] = MWWorld::Ptr(&s_side->ref);
        const int before = int(s_side->body.place->before.size());
        for (int i = 0; i < int(s_side->followers.size()); i++)
            all[i < before ? i - 1000 : own + 1 + i] = MWWorld::Ptr(&s_side->followers[size_t(i)]);
        return all;
    }
    bool MechanicsManager::playAnimationGroup(const MWWorld::Ptr& p, std::string_view group, int, uint32_t)
    {
        const AnimGroupId idle = AnimGroupId(ANIM_IDLE2 + (group[4] - '0') - 2);
        s_idles++;
        return character_play_idle(&p.mRef->mSide->body.character, &s_set, idle);
    }
    bool MechanicsManager::checkAnimationPlaying(const MWWorld::Ptr& p, std::string_view group) const
    {
        int idle = group[4] - '0';
        return character_idles(&p.mRef->mSide->body.character, AnimGroupId(ANIM_IDLE2 + idle - 2));
    }
    float Environment::getFrameDuration() const
    {
        return kFrame;
    }
}

namespace
{
    // Actors::updateMovementSpeed (apps/openmw/mwmechanics/actors.cpp).
    void update_movement_speed(Side& side)
    {
        if (side.sequence.isEmpty() || !side.sequence.getActivePackage().useVariableSpeed())
            return;
        const float distance
            = (side.sequence.getActivePackage().getDestination() - side.ref.mPosition.asVec3()).length();
        constexpr float decelerateDist = 512.f;
        if (distance < decelerateDist)
        {
            const float speedCoef = std::max(0.7f, 0.2f + 0.8f * distance / decelerateDist);
            side.movement.mPosition[0] *= speedCoef;
            side.movement.mPosition[1] *= speedCoef;
        }
    }

    ESM::AIPackageList record(const std::vector<AiPackage>& packages)
    {
        ESM::AIPackageList list;
        for (const AiPackage& p : packages)
        {
            ESM::AIPackage out{};
            const int16_t hours = int16_t(p.hours);
            switch (p.kind)
            {
                case AI_WANDER:
                    out.mType = ESM::AI_Wander;
                    out.mWander = { int16_t(p.distance), hours, 0, {}, p.repeats };
                    std::copy(p.idles, p.idles + 8, out.mWander.mIdle);
                    break;
                case AI_TRAVEL:
                    out.mType = ESM::AI_Travel;
                    out.mTravel = { p.to.x, p.to.y, p.to.z, p.repeats };
                    break;
                default:
                    out.mType = p.kind == AI_FOLLOW ? ESM::AI_Follow : ESM::AI_Escort;
                    out.mTarget = { p.to.x, p.to.y, p.to.z, hours, { p.target }, p.repeats };
                    out.mCellName = p.cell;
            }
            list.mList.push_back(out);
        }
        return list;
    }

    // As the scripts' functions do (apps/openmw/mwscript/aiextensions.cpp).
    void give_openmw(Side& side, const AiPackage& p)
    {
        const MWWorld::Ptr actor(&side.ref);
        const ESM::RefId target = ESM::RefId::stringRefId(p.target ? p.target : "");
        switch (p.kind)
        {
            case AI_WANDER:
                side.sequence.stack(MWMechanics::AiWander(p.distance, int(p.hours), 0,
                                        std::vector<unsigned char>(p.idles, p.idles + 8), p.repeats),
                    actor);
                break;
            case AI_TRAVEL:
                side.sequence.stack(MWMechanics::AiTravel(p.to.x, p.to.y, p.to.z, p.repeats), actor);
                break;
            case AI_FOLLOW:
                side.sequence.stack(
                    MWMechanics::AiFollow(target, p.cell, p.hours, p.to.x, p.to.y, p.to.z, p.repeats), actor);
                break;
            default:
                side.sequence.stack(
                    MWMechanics::AiEscort(target, p.cell, int(p.hours), p.to.x, p.to.y, p.to.z, p.repeats), actor);
        }
    }

    // OpenMW's copy: its AI, then what CharacterController::update takes
    // from the movement it asks for.
    void step_openmw(Side& side)
    {
        s_side = &side;
        side.put();
        MWMechanics::CharacterController controller;
        if (side.hello_timer >= 0.25f) // as Actors::update does, for them all
            side.hello_timer = 0.0f;
        side.sequence.execute(MWWorld::Ptr(&side.ref), controller, kFrame);
        MWMechanics::Actors().updateGreetingState(MWWorld::Ptr(&side.ref), side.actor, side.hello_timer > 0);
        update_movement_speed(side);
        side.hello_timer += kFrame;
        const CharacterAsk ask{ side.movement.mPosition[0], side.movement.mPosition[1], side.movement.mRotation[2],
            side.stats.mRun };
        const float tilt = side.movement.mRotation[0];
        side.movement = MWMechanics::Movement();
        side.body.step(ask, tilt);
    }

    // Guar's copy.
    struct Ours
    {
        Body body;
        AiSequence ai{};
        std::vector<AiTask> tasks;
        Dice dice;
        std::vector<uint16_t> room;
        AiWorld world{};

        Ours(const Ours&) = delete;
        explicit Ours(const Place& p)
            : body(p)
            , tasks(p.packages.size() + 1)
        {
            dice_seed(&dice, p.seed);
            for (size_t i = 0; i < p.packages.size(); i++)
                tasks[i].what = p.packages[i];
            ai_sequence_init(&ai, tasks.data(), int(p.packages.size()), &dice);
            world.ctx = this;
            world.outside = p.outside;
            world.dice = &dice;
            world.idle_chance = kIdleChance;
            world.activate_distance = kActivate;
            world.hours_a_second = 30.0f / 3600.0f;
            world.greets_within = float(p.hello) * kGreetDistance;
            world.greets_for = kGreetDuration;
            world.greets_again = kGreetReset;
            world.blocked = [](void* c, V3 a, V3 b, AiRay ray) {
                const Ours* o = static_cast<Ours*>(c);
                return o->body.place->blocked(o->body.doors, a, b, ray);
            };
            world.door = [](void* c, V3 at, float yaw, float reach) {
                return static_cast<Ours*>(c)->door(at, yaw, reach) != nullptr;
            };
            world.open = [](void* c, V3 at, float yaw, V3 next) { static_cast<Ours*>(c)->open(at, yaw, next); };
            world.turns = [](void*, const void* square, uint32_t door) {
                return (*static_cast<const std::vector<Door>*>(square))[door].mTurning > 0;
            };
            world.edge = [](void* c, V3 at) {
                const Place& q = *static_cast<Ours*>(c)->body.place;
                return q.outside && ai_near_edge(at, q.squares[0].x, q.squares[0].y);
            };
            world.occupied
                = [](void* c, V3 at, float r) { return static_cast<Ours*>(c)->body.place->occupied(at, r); };
            world.wet = [](void* c, V3 at) {
                const Place& q = *static_cast<Ours*>(c)->body.place;
                return ai_over_water(at.z, q.ground(at.x, at.y), q.water);
            };
            world.find = [](void* c, AiTask* task, AiOther* out) {
                const Place& q = *static_cast<Ours*>(c)->body.place;
                if (!q.other.present || strcmp(task->what.target, kOther) != 0)
                    return false;
                *out = { q.other.at, q.other_npc ? 64.0f : q.other_half, 1, q.kind.creature ? q.half.y : 64.0f,
                    q.before.empty(), nullptr };
                for (const auto* list : { &q.before, &q.after })
                    for (const auto& [npc, half] : *list)
                    {
                        out->followers++;
                        out->widest = std::max(out->widest, npc ? 64.0f : half);
                    }
                return true;
            };
            world.sees = [](void* c, const AiOther* other) {
                const Ours* o = static_cast<Ours*>(c);
                return !o->body.place->blocked(o->body.doors, o->body.at, other->at, AI_RAY_DOORS);
            };
            world.in_cell = [](void* c, const char* name) {
                return !static_cast<Ours*>(c)->body.place->outside && strcmp(name, kHere) == 0;
            };
            world.in_square = [](void* c, float x, float y) {
                const Ours* o = static_cast<Ours*>(c);
                const Square& here = o->body.place->squares[o->body.place->square_at(o->body.at.x)];
                return o->body.place->outside && int(std::floor(x / 8192.f)) == here.x
                    && int(std::floor(y / 8192.f)) == here.y;
            };
            world.room = [](void* c, int places) {
                static_cast<Ours*>(c)->room.assign(size_t(places) + 1, 0);
                return static_cast<Ours*>(c)->room.data();
            };
        }

        // getNearbyDoor, and openDoors.
        Door* door(V3 at, float yaw, float reach)
        {
            for (Door& d : body.doors[body.place->square_at(at.x)])
                if (d.mPosition.rot[2] == d.mPlaced.rot[2] && !d.mTurning
                    && ai_faces_door(at, yaw, { d.mPosition.pos[0], d.mPosition.pos[1], 0.0f }, reach))
                    return &d;
            return nullptr;
        }
        void open(V3 at, float yaw, V3 next)
        {
            Door* d = door(at, yaw, kActivate);
            const float half = body.place->half.z;
            if (d && !d->mTeleport && !d->mLocked
                && Place::door_between(*d, { at.x, at.y, at.z + half }, { next.x, next.y, next.z + half }))
                d->mOpen = true;
        }

        // Returns the idle its package starts, if it does.
        int step(float dt = kFrame)
        {
            const Place& p = *body.place;
            const Square& here = p.squares[p.square_at(body.at.x)];
            world.cell = &here;
            world.grid = here.has_grid ? &here.guar : nullptr;
            world.player = p.player.at;
            const osg::Vec3f agent = p.agent();
            AiBody b{};
            b.position = body.at;
            b.yaw = body.yaw;
            b.pitch = body.pitch;
            b.half_x = p.half.x;
            b.half_y = p.half.y;
            b.height = p.half.z;
            b.girth = p.kind.creature ? p.half.y : 64.0f;
            b.walk_speed = body.max_speed(false);
            b.run_speed = body.max_speed(true);
            b.effort = character_effort(&body.character);
            b.runs = body.character.run;
            b.agent_height = agent.z();
            b.agent_reach = std::max(agent.x(), std::max(agent.y(), agent.z()));
            b.opens_doors = p.kind.biped;
            b.by_z = p.swims || p.kind.flies;
            b.swims = p.swims;
            b.only_swims = p.only_swims;
            b.only_flies = p.kind.flies;
            b.idles = p.idles;
            for (int i = 2; i <= 9; i++)
                if (character_idles(&body.character, AnimGroupId(ANIM_IDLE2 + i - 2)))
                    b.idle = uint8_t(i);
            AiOrders orders;
            ai_sequence_step(&ai, &world, &b, false, dt, &orders);
            if (orders.idle)
                character_play_idle(&body.character, &s_set, AnimGroupId(ANIM_IDLE2 + orders.idle - 2));
            body.step({ orders.side, orders.forward, orders.turn, orders.run }, orders.tilt, dt);
            return ai.greeting.state == GREETING_NOW ? 0 : orders.idle;
        }
    };

    struct Totals
    {
        int places = 0, apart = 0, walks = 0, arrivals = 0, idles = 0, evasions = 0, manual = 0, doors = 0;
        int ended[5] = {}, given = 0, opened = 0, crossed = 0, slams = 0, greetings = 0;
        long runs = 0, moving[5] = {}; // frames
        int longest = 0; // steps of a path
        float off = 0.0f; // the most either was off in a step
        float steepest = 0.0f; // the most one looked up or down (radians)
        long frames = 0;
    };

    int open_doors(const std::vector<Door>* doors)
    {
        int n = 0;
        for (int i = 0; i < 2; i++)
            n += int(std::count_if(doors[i].begin(), doors[i].end(), [](const Door& d) { return d.mOpen; }));
        return n;
    }

    // Both copies in one place for so many frames. False once they differ.
    bool compare(Place& p, int frames, bool verbose, Totals& t, const char* name)
    {
        make_set(p.idles);
        s_prng.seed(p.seed);
        Side omw(p);
        s_side = &omw;
        omw.sequence.fill(record(p.packages));
        Ours ours(p);
        t.places++;
        int was = -1, walks = 0, square = 0;
        const int opened = open_doors(omw.body.doors);
        bool evading = false;
        for (int f = 0; f < frames; f++)
        {
            p.other.step();
            p.player.step();
            const bool greets = ours.ai.greeting.state == GREETING_NOW;
            if (const auto given = p.given.find(f); given != p.given.end())
            {
                give_openmw(omw, given->second);
                ai_sequence_give(&ours.ai, &given->second, &ours.dice);
                t.given++;
            }
            if (const int d = omw.body.slam(f); d >= 0)
            {
                std::vector<Door>& theirs = omw.body.doors[p.square_at(omw.body.at.x)];
                std::vector<Door>& own = ours.body.doors[p.square_at(ours.body.at.x)];
                ours.body.slam(f);
                s_side = &omw;
                if (omw.sequence.getTypeId() != MWMechanics::AiPackageTypeId::AvoidDoor) // rotateDoor
                {
                    omw.sequence.stack(
                        MWMechanics::AiAvoidDoor(MWWorld::Ptr(&theirs[size_t(d)])), MWWorld::Ptr(&omw.ref));
                    ai_reaction_start(&ours.dice); // a timer every package has, which this one never looks at
                }
                const float* at = own[size_t(d)].mPosition.pos;
                ai_sequence_avoid(&ours.ai, { at[0], at[1], at[2] }, &own, uint32_t(d));
                t.slams++;
            }
            step_openmw(omw);
            ours.step();
            omw.body.turn_doors();
            ours.body.turn_doors();
            t.frames++;
            // Now and then something moves it up or down.
            if (f % 900 == 450)
            {
                const float by = float((f / 900 * 137 + 60) % 400 - 200);
                omw.body.shift(by);
                ours.body.shift(by);
            }
            t.greetings += !greets && ours.ai.greeting.state == GREETING_NOW;
            const Wander& w = ours.ai.wander;
            if (w.state != was && ours.ai.last == AI_WANDER)
            {
                walks += w.state == WANDER_WALK;
                t.manual += w.state == WANDER_WALK && w.manual;
                t.idles += w.state == WANDER_IDLE && w.idle;
                t.arrivals += was == WANDER_WALK && w.state == WANDER_CHOOSE;
                t.doors += was == WANDER_WALK && w.state == WANDER_MOVE;
                was = w.state;
            }
            const int last = ours.ai.last < 0 ? 0 : ours.ai.last;
            t.ended[last] += ours.ai.done && ours.ai.last >= 0;
            t.moving[last] += ours.body.character.move == CHARACTER_FORWARD;
            t.runs += ours.body.character.runs;
            t.crossed += p.square_at(ours.body.at.x) != square;
            square = p.square_at(ours.body.at.x);
            t.longest = std::max(t.longest, int(ours.ai.walk.count));
            bool now = pathwalk_evading(&ours.ai.walk);
            t.evasions += now && !evading;
            evading = now;
            const V3 a = omw.body.at, b = ours.body.at;
            Misc::Rng::Generator check;
            check.seed(ours.dice.state);
            float off = std::max(std::hypot(a.x - b.x, a.y - b.y),
                std::max(std::abs(a.z - b.z),
                    100.0f
                        * std::max(std::abs(float(Misc::normalizeAngle(omw.body.yaw - ours.body.yaw))),
                            std::abs(omw.body.pitch - ours.body.pitch))));
            t.off = std::max(t.off, off);
            t.steepest = std::max(t.steepest, std::abs(omw.body.pitch));
            // How the last digit rounds (turning a vector with a matrix, or
            // with sines) isn't followed further: both go on from one place.
            ours.body.at = omw.body.at;
            ours.body.yaw = omw.body.yaw;
            ours.body.pitch = omw.body.pitch;
            const bool same = check == s_prng && int(omw.sequence.getLastRunTypeId()) == ours.ai.last
                && omw.sequence.isPackageDone() == ours.ai.done
                && int(omw.actor.getGreetingState()) == ours.ai.greeting.state
                && open_doors(omw.body.doors) == open_doors(ours.body.doors);
            if (off > kTolerance || !same)
            {
                printf("  %s: apart after %d frames: OpenMW's at %.3f %.3f %.3f turned %.4f %.4f, Guar's at %.3f "
                       "%.3f %.3f turned %.4f %.4f%s (doing %d and %d%s, wandering state %d%s)\n",
                    name, f + 1, a.x, a.y, a.z, omw.body.yaw, omw.body.pitch, b.x, b.y, b.z, ours.body.yaw,
                    ours.body.pitch, check == s_prng ? "" : ", rolls differ", int(omw.sequence.getLastRunTypeId()),
                    ours.ai.last, omw.sequence.isPackageDone() == ours.ai.done ? "" : ", one has ended", w.state,
                    w.manual ? ", manual" : "");
                t.apart++;
                t.walks += walks;
                return false;
            }
        }
        t.opened += open_doors(ours.body.doors) - opened;
        t.walks += walks;
        if (verbose)
            printf("  %s: the same for %d frames, %d walks\n", name, frames, walks);
        return true;
    }

    Place random_place(uint32_t seed);
    Place random_errand(uint32_t seed);

    // What actors did in a while, whoever decided it.
    struct Did
    {
        double seconds = 0.0, far = 0.0, off = 0.0; // off: from where it goes to, times seconds
        long walks = 0, idles = 0;

        // A minute's worth of each.
        double a_minute(double of) const { return seconds > 0.0 ? of * 60.0 / seconds : 0.0; }
    };

    // Steps of dt seconds: it sets off when it moves after a second and a bit
    // still.
    template <class Step>
    void watch(Did& did, const Body& body, float seconds, float dt, Step step)
    {
        float still = 10.0f;
        for (float t = 0.0f; t < seconds; t += dt)
        {
            const V3 was = body.at;
            step();
            const float far = std::sqrt((body.at.x - was.x) * (body.at.x - was.x)
                + (body.at.y - was.y) * (body.at.y - was.y) + (body.at.z - was.z) * (body.at.z - was.z));
            did.seconds += dt;
            did.far += far;
            if (far > 0.0f)
            {
                did.walks += still > 1.2f;
                still = 0.0f;
            }
            else
                still += dt;
        }
    }

    // Far from the player Guar's actors think only a few times a second
    // (scene/actors.h). They can't do the same as OpenMW's then, but they
    // should do as much: how often each kind sets off, how far it goes and how
    // often it idles, OpenMW's at 60 steps a second and Guar's at their own.
    // Idles come up to a thought late, each time one ends: fewer in all.
    int compare_amounts(int places, float minutes, uint32_t first, float every)
    {
        const char* const kinds[] = { "walk on a grid", "walk without one", "swim", "fly" };
        Did theirs[4], ours[4];
        for (uint32_t i = 0; i < uint32_t(places); i++)
        {
            Place p = random_place(first + i);
            if (every > 0.25f)
                p.hello = 0; // who thinks so seldom is too far off to greet them
            if (p.packages[0].distance == 0
                || (p.outside && p.start.x < float(p.squares[0].x * 8192 - 7000)))
                continue; // one that stays, or stands past the edge of what's loaded
            const int kind = p.kind.flies ? 3 : p.swims ? 2 : p.squares[0].guar.count > 1 ? 0 : 1;
            make_set(p.idles);
            s_prng.seed(p.seed);
            Side omw(p);
            s_side = &omw;
            omw.sequence.fill(record(p.packages));
            s_idles = 0;
            const Wanderer player = p.player;
            watch(theirs[kind], omw.body, minutes * 60.0f, kFrame, [&] {
                p.player.step();
                step_openmw(omw);
            });
            theirs[kind].idles += s_idles;
            p.player = player;
            Ours guar(p);
            float frames = 0.0f;
            watch(ours[kind], guar.body, minutes * 60.0f, every, [&] {
                for (frames += every; frames >= kFrame * 0.5f; frames -= kFrame)
                    p.player.step();
                ours[kind].idles += guar.step(every) != 0;
            });
        }
        int apart = 0;
        printf("airef: OpenMW's actors, and Guar's thinking %.1f times a second (each a minute):\n", 1.0f / every);
        for (int k = 0; k < 4; k++)
        {
            const Did &a = theirs[k], &b = ours[k];
            const double pairs[3][2] = { { a.a_minute(a.walks), b.a_minute(b.walks) },
                { a.a_minute(a.far), b.a_minute(b.far) }, { a.a_minute(a.idles), b.a_minute(b.idles) } };
            const double least[3] = { 0.85, 0.85, 0.5 }, most[3] = { 1.15, 1.1, 1.1 };
            bool ok = true;
            for (int i = 0; i < 3; i++)
                ok = ok && pairs[i][1] > pairs[i][0] * least[i] && pairs[i][1] < pairs[i][0] * most[i];
            apart += !ok;
            printf("  %s %-17s set off %5.2f and %5.2f times, went %5.0f and %5.0f units, idled %5.2f and %5.2f times "
                   "(%.0f minutes)\n",
                ok ? "ok  " : "DIFF", kinds[k], pairs[0][0], pairs[0][1], pairs[1][0], pairs[1][1], pairs[2][0],
                pairs[2][1], a.seconds / 60.0);
        }
        return apart;
    }

    // The same for those who travel, follow and lead: how far they went, and
    // how far off they were from where they went to (or whom they led). The
    // few that something keeps going to and fro or in circles for ever, of
    // either's, would hide the rest: they're counted.
    int compare_errands(int places, float minutes, uint32_t first, float every)
    {
        const char* const kinds[] = { "travel", "lead", "follow" };
        constexpr double kForEver = 2000.0; // units a minute, all along
        Did theirs[3], ours[3];
        int circling[3][2] = {};
        for (uint32_t i = 0; i < uint32_t(places); i++)
        {
            Did a, b;
            Place p = random_errand(first + i);
            if (every > 0.25f)
                p.hello = 0; // who thinks so seldom is too far off to greet them
            const int kind = int(i % 3);
            AiPackage package = p.packages[0];
            const float x = p.start.x + float(int(i * 7919 % 3000)) - 1500.0f, y = p.start.y + 1200.0f;
            package.kind = int8_t(AI_TRAVEL + kind);
            package.repeats = true;
            package.hours = 0.0f;
            package.to = kind == 2 ? V3{ AI_NOWHERE, AI_NOWHERE, AI_NOWHERE } : V3{ x, y, p.ground(x, y) };
            package.target = kOther;
            package.cell = "";
            p.packages.assign(1, package);
            p.given.clear();
            p.other.stays = true;
            const Wanderer other = p.other, player = p.player;
            const auto off = [&](const Body& body) {
                const V3 to = kind == 0 ? package.to : p.other.at;
                return std::hypot(to.x - body.at.x, to.y - body.at.y);
            };
            make_set(p.idles);
            s_prng.seed(p.seed);
            Side omw(p);
            s_side = &omw;
            omw.sequence.fill(record(p.packages));
            watch(a, omw.body, minutes * 60.0f, kFrame, [&] {
                p.other.step();
                p.player.step();
                step_openmw(omw);
                a.off += off(omw.body) * kFrame;
            });
            p.other = other;
            p.player = player;
            Ours guar(p);
            float frames = 0.0f;
            watch(b, guar.body, minutes * 60.0f, every, [&] {
                for (frames += every; frames >= kFrame * 0.5f; frames -= kFrame)
                {
                    p.other.step();
                    p.player.step();
                }
                guar.step(every);
                b.off += off(guar.body) * every;
            });
            circling[kind][0] += a.a_minute(a.far) > kForEver;
            circling[kind][1] += b.a_minute(b.far) > kForEver;
            if (a.a_minute(a.far) > kForEver || b.a_minute(b.far) > kForEver)
                continue;
            for (const auto& [sum, one] : { std::pair<Did*, const Did*>{ &theirs[kind], &a }, { &ours[kind], &b } })
            {
                sum->seconds += one->seconds;
                sum->far += one->far;
                sum->off += one->off;
            }
        }
        int apart = 0;
        for (int k = 0; k < 3; k++)
        {
            const Did &a = theirs[k], &b = ours[k];
            const double far[2] = { a.a_minute(a.far), b.a_minute(b.far) };
            const double off[2] = { a.off / a.seconds, b.off / b.seconds };
            // Who takes longer steps gets stuck less, so nearer.
            const bool ok = far[1] > far[0] * 0.8 && far[1] < far[0] * 1.2 && off[1] > off[0] * 0.7
                && off[1] < off[0] * 1.2;
            apart += !ok;
            printf("  %s %-17s went %5.0f and %5.0f units, %4.0f and %4.0f off on average (%.0f minutes; %d and %d "
                   "went on for ever)\n",
                ok ? "ok  " : "DIFF", kinds[k], far[0], far[1], off[0], off[1], a.seconds / 60.0, circling[k][0],
                circling[k][1]);
        }
        return apart;
    }

    // Guar's grid from OpenMW's, as the converter writes it.
    void finish_grid(Square& p, bool outside)
    {
        std::vector<std::vector<uint16_t>> to(p.grid->mPoints.size());
        for (const auto& e : p.grid->mEdges)
            to[e.mV0].push_back(uint16_t(e.mV1));
        std::vector<int> part(to.size(), -1);
        // The made-up grids' links all go both ways, as the game's do: a
        // part is what a walk along them reaches.
        int parts = 0;
        for (size_t i = 0; i < to.size(); i++)
        {
            if (part[i] >= 0)
                continue;
            std::vector<size_t> todo{ i };
            part[i] = parts;
            while (!todo.empty())
            {
                size_t v = todo.back();
                todo.pop_back();
                for (uint16_t w : to[v])
                    if (part[w] < 0)
                    {
                        part[w] = parts;
                        todo.push_back(w);
                    }
            }
            parts++;
        }
        for (size_t i = 0; i < to.size(); i++)
        {
            const auto& q = p.grid->mPoints[i];
            GridPoint g{ { q.mX, q.mY, q.mZ }, uint16_t(p.links.size()), uint16_t(part[i]), uint8_t(to[i].size()), {} };
            p.links.insert(p.links.end(), to[i].begin(), to[i].end());
            p.points.push_back(g);
        }
        p.guar.points = p.points.data();
        p.guar.links = p.links.data();
        p.guar.count = int(p.points.size());
        p.guar.corner[0] = outside ? p.x * 8192 : 0;
        p.guar.corner[1] = outside ? p.y * 8192 : 0;
        p.has_grid = p.guar.count > 0;
    }

    // Points at random round a place in the cell, each linked to a couple of
    // others, both ways, in no order.
    void fill_grid(const Place& p, Square& q, std::mt19937& g, float mx, float my, float spread, int size)
    {
        auto real = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(g); };
        auto whole = [&](int a, int b) { return std::uniform_int_distribution<int>(a, b)(g); };
        const float cx = p.outside ? float(q.x * 8192) : 0.0f, cy = p.outside ? float(q.y * 8192) : 0.0f;
        for (int i = 0; i < size; i++)
        {
            int x = int(mx + real(-spread, spread)), y = int(my + real(-spread, spread));
            q.grid->mPoints.push_back({ x, y, int(p.ground(cx + float(x), cy + float(y))) + whole(0, 30) });
        }
        for (int i = 1; i < size; i++)
            for (int k = whole(0, 2); k >= 0; k--)
            {
                size_t a = size_t(i), b = size_t(whole(0, 5) ? whole(0, i - 1) : i - 1);
                if (whole(0, 14) == 0)
                    continue; // some points in parts of their own
                bool there = false;
                for (const auto& e : q.grid->mEdges)
                    there |= e.mV0 == a && e.mV1 == b;
                if (!there && a != b)
                {
                    q.grid->mEdges.push_back({ a, b });
                    q.grid->mEdges.push_back({ b, a });
                }
            }
        std::shuffle(q.grid->mEdges.begin(), q.grid->mEdges.end(), g);
        finish_grid(q, p.outside);
    }

    // The player walks about near where it began, and stands now and then.
    void add_player(Place& p, uint32_t seed)
    {
        std::mt19937 g(seed + 77000000);
        auto real = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(g); };
        const int hellos[] = { 0, 10, 30, 30, 60, 100 };
        p.hello = hellos[std::uniform_int_distribution<int>(0, 5)(g)];
        p.player.g.seed(seed + 78000000);
        p.player.stays = true;
        p.player.middle = p.start;
        p.player.spread = real(100.0f, 900.0f);
        p.player.slope = p.slope;
        const float x = p.start.x + real(-600.0f, 600.0f);
        p.player.at = p.player.to = { x, p.start.y + real(-600.0f, 600.0f), p.ground(x, 0.0f) };
    }

    // Someone with nothing to do, as nearly everyone is.
    Place random_place(uint32_t seed)
    {
        std::mt19937 g(seed);
        auto real = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(g); };
        auto whole = [&](int a, int b) { return std::uniform_int_distribution<int>(a, b)(g); };
        Place p;
        Square& here = p.squares[0];
        p.seed = uint32_t(whole(1, 2000000000));
        p.outside = whole(0, 1);
        if (p.outside)
        {
            here.x = whole(-20, 20);
            here.y = whole(-20, 20);
        }
        float cx = p.outside ? float(here.x * 8192) : 0.0f, cy = p.outside ? float(here.y * 8192) : 0.0f;
        // Now and then right at the edge of what's loaded.
        float mx = p.outside && whole(0, 19) == 0 ? -7900.0f : real(2000.0f, 6000.0f), my = real(2000.0f, 6000.0f);
        p.start = { cx + mx, cy + my, 0.0f };
        p.slope = whole(0, 2) == 0 ? real(-0.3f, 0.3f) : 0.0f;
        int size = whole(0, 9) == 0 ? whole(0, 1) : whole(2, 60);
        float spread = real(300.0f, 1500.0f);
        fill_grid(p, here, g, mx, my, spread, size);
        for (int i = whole(0, 12); i > 0; i--)
        {
            Circle c{ p.start.x + real(-spread, spread), p.start.y + real(-spread, spread), real(20.0f, 90.0f) };
            if (std::hypot(c.x - p.start.x, c.y - p.start.y) > c.radius + 5.0f)
                (whole(0, 2) ? p.things : p.actors).push_back(c);
        }
        for (int i = whole(0, 3); i > 0; i--)
        {
            Door d;
            d.mPosition = ESM::Position{ { p.start.x + real(-spread, spread), p.start.y + real(-spread, spread), 0.0f },
                { 0.0f, 0.0f, 1.0f } };
            d.mPlaced = d.mPosition;
            if (whole(0, 2) == 0) // it stands open
            {
                d.mPosition.rot[2] += 1.5f;
                d.mOpen = true;
            }
            if (!Place::in_door(d, p.start.x, p.start.y))
                here.doors.push_back(d);
        }
        if (whole(0, 3) == 0)
            p.water = real(-60.0f, 20.0f);
        p.yaw = real(-3.1f, 3.1f);
        int kind = whole(0, 13);
        p.kind.biped = kind < 7;
        p.kind.creature = kind >= 5;
        p.kind.flies = kind == 10 || kind == 12;
        p.swims = kind == 11 || kind == 13;
        p.only_swims = kind == 11;
        p.kind.walk = p.kind.swim = p.kind.fly = whole(0, 5) ? real(60.0f, 260.0f) : real(5.0f, 700.0f);
        p.kind.run = p.kind.walk;
        p.kind.stride = whole(0, 2) ? 1.0f : real(0.8f, 1.4f);
        p.half = { real(10.0f, 60.0f), real(10.0f, 60.0f), real(20.0f, 90.0f) };
        const int distances[] = { 0, 128, 256, 512, 1000, 2000 };
        AiPackage package{};
        package.kind = AI_WANDER;
        package.repeats = true;
        package.distance = distances[whole(0, 5)];
        package.hours = whole(0, 5) == 0 ? 1.0f : 0.0f; // two minutes
        for (uint8_t& i : package.idles)
            i = uint8_t(whole(0, 1) ? whole(0, 60) : 0);
        p.packages.push_back(package);
        for (int i = 2; i <= 9; i++)
            if (whole(0, 8))
                p.idles |= uint16_t(1u << i);
        add_player(p, seed);
        return p;
    }

    // Someone with somewhere to go, in such a place.
    Place random_errand(uint32_t seed)
    {
        Place p = random_place(seed + 5000000);
        std::mt19937 g(seed + 9000000);
        auto real = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(g); };
        auto whole = [&](int a, int b) { return std::uniform_int_distribution<int>(a, b)(g); };
        const float spread = real(300.0f, 1800.0f);
        if (p.outside && p.start.x >= float(p.squares[0].x * 8192) && whole(0, 1))
        {
            // Everything moves to the border, with a cell on its other side.
            p.two = true;
            Square &west = p.squares[0], &east = p.squares[1];
            const float mx = real(7200.0f, 8100.0f), my = p.start.y - float(west.y * 8192);
            const float by = float(west.x * 8192) + mx - p.start.x;
            p.start.x += by;
            for (auto* circles : { &p.things, &p.actors })
                for (Circle& c : *circles)
                    c.x += by;
            for (Door& d : west.doors)
            {
                d.mPosition.pos[0] += by;
                d.mPlaced.pos[0] += by;
            }
            east.x = west.x + 1;
            east.y = west.y;
            west.grid = new_grid();
            west.points.clear();
            west.links.clear();
            fill_grid(p, west, g, mx, my, spread, whole(0, 40));
            fill_grid(p, east, g, mx - 8192.0f, my, spread, whole(0, 40));
            for (size_t i = west.doors.size(); i-- > 0;)
                if (p.square_at(west.doors[i].mPosition.pos[0]))
                {
                    east.doors.push_back(west.doors[i]);
                    west.doors.erase(west.doors.begin() + long(i));
                }
        }
        for (Square& q : p.squares)
        {
            // Doors in the middle of links, where they're walked into, but not
            // straight on them: how the angle to one right behind an actor
            // rounds would decide whether OpenMW's sees it.
            for (int i = q.grid->mEdges.empty() ? 0 : whole(0, 6); i > 0; i--)
            {
                const ESM::Pathgrid::Edge& e = q.grid->mEdges[size_t(whole(0, int(q.grid->mEdges.size()) - 1))];
                const ESM::Pathgrid::Point &a = q.grid->mPoints[e.mV0], &b = q.grid->mPoints[e.mV1];
                Door d;
                d.mPosition = ESM::Position{ { float(q.guar.corner[0]) + float(a.mX + b.mX) / 2.0f + 3.0f,
                                                 float(q.guar.corner[1]) + float(a.mY + b.mY) / 2.0f - 5.0f, 0.0f },
                    { 0.0f, 0.0f, 1.0f } };
                d.mPlaced = d.mPosition;
                if (!Place::in_door(d, p.start.x, p.start.y))
                    q.doors.push_back(d);
            }
            for (Door& d : q.doors)
            {
                d.mLocked = whole(0, 3) == 0;
                d.mTeleport = whole(0, 5) == 0;
            }
        }
        if (!p.kind.creature)
            p.kind.run = p.kind.walk * real(1.2f, 3.0f);

        auto package = [&] {
            AiPackage out = p.packages[0]; // wandering, as it would
            out.repeats = whole(0, 2) != 0;
            out.target = out.cell = "";
            const int kind = whole(0, 9); // 2 wander, 2 travel, 4 follow, 2 lead
            if (kind < 2)
            {
                for (uint8_t& i : out.idles)
                    i = uint8_t(whole(0, 1) ? whole(0, 60) : 0);
                out.distance = whole(0, 2) * 300;
                out.hours = float(whole(0, 2));
                return out;
            }
            out.kind = kind < 4 ? AI_TRAVEL : kind < 8 ? AI_FOLLOW : AI_ESCORT;
            const float far = whole(0, 9) == 0 ? 9000.0f : spread * 1.3f;
            out.to = { p.start.x + real(-far, far), p.start.y + real(-far, far), 0.0f };
            out.to.z = p.ground(out.to.x, out.to.y) + real(-10.0f, 30.0f);
            if (kind < 4)
                return out;
            const int where = whole(0, 9);
            if (where == 0)
                out.to.z = AI_NOWHERE;
            else if (where < (out.kind == AI_FOLLOW ? 9 : 2))
                out.to = { AI_NOWHERE, AI_NOWHERE, AI_NOWHERE };
            out.hours = float(whole(0, 1) * whole(1, 2));
            out.target = whole(0, 9) ? kOther : kNobody;
            out.cell = whole(0, 3) ? "" : whole(0, 2) ? kHere : kElsewhere;
            return out;
        };
        std::vector<AiPackage> packages;
        for (int i = whole(1, 4); i > 0; i--)
            packages.push_back(package());
        for (int i = whole(0, 3); i > 0; i--)
        {
            AiPackage given = package();
            if (given.kind == AI_FOLLOW && whole(0, 1))
                given.hours = real(0.0f, 1.0f);
            p.given[whole(60, 9000)] = given;
        }
        p.packages = packages;
        for (int i = whole(0, 4); i > 0; i--)
            p.slams[whole(60, 9000)] = whole(5, 300);

        p.other.g.seed(seed);
        p.other.middle = p.other.to = p.start;
        p.other.spread = spread;
        p.other.slope = p.slope;
        const float x = p.start.x + real(-600.0f, 600.0f);
        p.other.at = { x, p.start.y + real(-600.0f, 600.0f), p.ground(x, 0.0f) };
        p.other_npc = whole(0, 2) != 0;
        p.other_half = real(10.0f, 80.0f);
        for (auto* list : { &p.before, &p.after })
            for (int i = whole(0, 2); i > 0; i--)
                list->push_back({ whole(0, 1) != 0, real(10.0f, 90.0f) });
        return p;
    }

    int run_cases(const char* path, int frames, bool verbose, Totals& t)
    {
        FILE* f = fopen(path, "r");
        if (!f)
        {
            perror(path);
            return 1;
        }
        Place grid;
        char word[16];
        uint32_t seed = 1;
        while (fscanf(f, "%15s", word) == 1)
        {
            if (!strcmp(word, "grid"))
            {
                grid = Place();
                Square& q = grid.squares[0];
                int n, m, x, y;
                if (fscanf(f, "%d %d %d %d", &n, &m, &x, &y) != 4)
                    return 1;
                grid.outside = x != 0 || y != 0;
                q.x = x / 8192;
                q.y = y / 8192;
                for (int i = 0; i < n; i++)
                {
                    int a, b, c;
                    if (fscanf(f, "%d %d %d", &a, &b, &c) != 3)
                        return 1;
                    q.grid->mPoints.push_back({ a, b, c });
                }
                for (int i = 0; i < m; i++)
                {
                    size_t a, b;
                    if (fscanf(f, "%zu %zu", &a, &b) != 2)
                        return 1;
                    q.grid->mEdges.push_back({ a, b });
                }
                finish_grid(q, grid.outside);
                continue;
            }
            Place p = grid; // an actor, on the same grid
            p.squares[0].guar.points = p.squares[0].points.data();
            p.squares[0].guar.links = p.squares[0].links.data();
            int biped, distance, hours, idles[8];
            if (fscanf(f, "%f %f %f %f %f %f %f %f %d %d %d %d %d %d %d %d %d %d %d", &p.start.x, &p.start.y, &p.start.z,
                    &p.yaw, &p.kind.walk, &p.half.x, &p.half.y, &p.half.z, &biped, &distance, &hours,
                    &idles[0], &idles[1], &idles[2], &idles[3], &idles[4], &idles[5], &idles[6], &idles[7])
                != 19)
                return 1;
            AiPackage package{};
            package.kind = AI_WANDER;
            package.repeats = true;
            package.distance = distance;
            package.hours = float(hours);
            std::copy(idles, idles + 8, package.idles);
            p.packages.push_back(package);
            p.kind.biped = biped != 0;
            p.kind.stride = 1.0f;
            p.idles = 0x3FC;
            p.seed = seed++;
            char name[32];
            snprintf(name, sizeof name, "actor %u", seed - 1);
            compare(p, frames, verbose, t, name);
        }
        fclose(f);
        return 0;
    }
}

int main(int argc, char** argv)
{
    int places = 400, errands = 400;
    float minutes = 3.0f;
    bool verbose = false;
    const char* cases = nullptr;
    float every = 0.0f;
    uint32_t first = 1;
    for (int i = 1; i < argc; i++)
    {
        if (!strcmp(argv[i], "--places") && i + 1 < argc)
            places = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--errands") && i + 1 < argc)
            errands = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--minutes") && i + 1 < argc)
            minutes = float(atof(argv[++i]));
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc)
            first = uint32_t(atoi(argv[++i]));
        else if (!strcmp(argv[i], "--cases") && i + 1 < argc)
            cases = argv[++i];
        else if (!strcmp(argv[i], "--every") && i + 1 < argc)
            every = float(atof(argv[++i]));
        else if (!strcmp(argv[i], "-v"))
            verbose = true;
        else
        {
            fprintf(stderr,
                "usage: airef [--places N] [--errands N] [--minutes M] [--seed S] [--cases FILE] [--every SECONDS] "
                "[-v]\n");
            return 2;
        }
    }
    if (every > 0.0f)
        return compare_amounts(places, minutes, first, every) + compare_errands(errands, minutes, first, every) != 0;
    const int frames = int(minutes * 60.0f / kFrame);
    Totals t, u;
    if (cases)
    {
        places = 1;
        errands = 0;
        if (run_cases(cases, frames, verbose, t))
            return 1;
    }
    char name[32];
    for (uint32_t i = 0; !cases && i < uint32_t(places); i++)
    {
        snprintf(name, sizeof name, "place %u", first + i);
        Place p = random_place(first + i);
        compare(p, frames, verbose, t, name);
    }
    for (uint32_t i = 0; i < uint32_t(errands); i++)
    {
        snprintf(name, sizeof name, "errand %u", first + i);
        Place p = random_errand(first + i);
        compare(p, frames, verbose, u, name);
    }
    if (places)
        printf(
            "airef: %d of %d actors did the same as OpenMW's for %.0f minutes each: %d walks (%d without a grid), "
            "%d ended, %d idles, %d times stuck, %d doors turned from, %d greetings; the longest way %d steps; the "
            "steepest look up or down %.0f degrees; at most %.4f off\n",
            t.places - t.apart, t.places, minutes, t.walks, t.manual, t.arrivals, t.idles, t.evasions, t.doors,
            t.greetings, t.longest, osg::RadiansToDegrees(t.steepest), t.off);
    if (errands)
    {
        const auto of = [&](int kind) { return double(u.moving[kind]) / 3600.0; };
        printf(
            "airef: %d of %d with errands did: on their way %.0f minutes wandering, %.0f travelling, %.0f following, "
            "%.0f escorting, %.0f of them running; %d, %d, %d and %d packages ended, %d given by scripts; %d doors "
            "opened, %d made way for, %d greetings; %d times into the next cell, %d stuck; at most %.4f off\n",
            u.places - u.apart, u.places, of(AI_WANDER), of(AI_TRAVEL), of(AI_FOLLOW), of(AI_ESCORT),
            double(u.runs) / 3600.0, u.ended[AI_WANDER], u.ended[AI_TRAVEL], u.ended[AI_FOLLOW], u.ended[AI_ESCORT],
            u.given, u.opened, u.slams, u.greetings, u.crossed, u.evasions, u.off);
    }
    return t.apart + u.apart != 0;
}

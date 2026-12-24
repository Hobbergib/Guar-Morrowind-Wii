// airef - Guar's wandering actors against OpenMW's, step by step, on the PC.
//
// Each place is made up from a seed: a path grid, things to walk into, doors,
// water, other actors, and an actor with its kind, speed and AI package. Two
// copies of the actor live there: one is told what to do by OpenMW's own
// AiWander (third_party/openmw/apps/openmw/mwmechanics, unchanged, in the
// stand-in world of openmw_world.hpp), the other by Guar's (source/ai/
// wander.c). Both are moved by the same code (Guar's character states and a
// simple walk among circles), at 60 steps a second, and roll the same random
// numbers; after every step both must stand in the same place, turned the
// same way, having rolled as often. Prints how much the actors did, so that
// it's seen what was compared; with -v, each place.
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

#include "apps/openmw/mwmechanics/aistate.hpp"
#include "apps/openmw/mwmechanics/aiwander.hpp"

extern "C" {
#include "ai/wander.h"
#include "scene/character.h"
#include "setmaker.h"
}

namespace
{
    constexpr float kFrame = 1.0f / 60.0f;
    constexpr float kActivate = 192.0f; // iMaxActivateDist
    constexpr float kIdleChance = 0.75f; // fIdleChanceMultiplier
    constexpr float kTolerance = 0.02f; // units (a step is 2 or 3), or 100ths of a radian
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

    struct Place
    {
        ESM::Pathgrid* grid = new_grid(); // OpenMW's
        std::vector<GridPoint> points; // Guar's
        std::vector<uint16_t> links;
        PathGrid guar{};
        bool has_grid = false, outside = false;
        int cell_x = 0, cell_y = 0;
        std::vector<Circle> things, actors;
        std::vector<MWWorld::LiveCellRef<ESM::Door>> doors;
        float slope = 0.0f, water = -FLT_MAX;
        // the actor
        V3 start{};
        float yaw = 0.0f;
        V3 half{ 29.0f, 29.0f, 66.5f };
        CharacterKind kind{};
        bool swims = false; // it's in water where it begins
        bool only_swims = false;
        WanderPackage package{};
        uint32_t seed = 1;
        uint16_t idles = 0; // what its animations have

        float ground(float x, float) const { return start.z + slope * (x - start.x); }
        bool in_circle(const std::vector<Circle>& circles, float x, float y) const
        {
            for (const Circle& c : circles)
                if ((x - c.x) * (x - c.x) + (y - c.y) * (y - c.y) < c.radius * c.radius)
                    return true;
            return false;
        }
        // Every 8 units along the line: in a thing, or a door, or an actor or
        // the ground.
        bool blocked(V3 a, V3 b, AiRay ray) const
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
                for (const auto& d : doors)
                    if (std::hypot(x - d.mPosition.pos[0], y - d.mPosition.pos[1]) < 20.0f)
                        return true;
                if (ray == AI_RAY_ALL
                    && (in_circle(actors, x, y) || (!swims && !kind.flies && z < ground(x, y) - 1.0f)))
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

    // One copy's body: what isn't the AI's.
    struct Body
    {
        const Place* place;
        V3 at;
        float yaw, pitch = 0.0f;
        Character character;

        explicit Body(const Place& p)
            : place(&p)
            , at(p.start)
            , yaw(p.yaw)
        {
            character_init(&character, &s_set);
        }
        float max_speed() const { return character_max_speed(&place->kind, place->swims); }
        float speed() const { return character_speed(&character, &place->kind, place->swims); }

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
            float x = at.x + (v[0] * c + ahead * s) * dt, y = at.y + (ahead * c - v[0] * s) * dt;
            if (place->in_circle(place->things, x, y) || place->in_circle(place->actors, x, y))
                return;
            at.x = x;
            at.y = y;
            at.z = by_z ? at.z - v[1] * std::sin(tilted) * dt : place->ground(x, y);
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
    MWWorld::LiveCellRefBase ref;
    MWWorld::CellStore cell;
    MWMechanics::Movement movement;
    std::vector<MWWorld::LiveCellRef<ESM::Door>> doors;

    explicit Side(const Place& p)
        : body(p)
    {
        ref.mSide = this;
        cell.mSide = this;
        cell.mCell.mExterior = p.outside;
        cell.mCell.mX = p.cell_x;
        cell.mCell.mY = p.cell_y;
        doors = p.doors;
        for (auto& d : doors)
            d.mSide = this;
        put();
    }
    void put()
    {
        const V3 at = body.at;
        ref.mPosition = ESM::Position{ { at.x, at.y, at.z }, { body.pitch, 0.0f, body.yaw } };
    }
};

namespace
{
    Side* s_side; // the one OpenMW's code runs for
    long s_idles; // it asked for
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
        static const Class c;
        return c;
    }
    CellStore* Ptr::getCell() const
    {
        return &mRef->mSide->cell;
    }
    std::vector<LiveCellRef<ESM::Door>>& CellStore::doors()
    {
        return mSide->doors;
    }
    MWMechanics::CreatureStats& Class::getCreatureStats(const Ptr&) const
    {
        static MWMechanics::CreatureStats stats;
        return stats;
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
    float Class::getCurrentSpeed(const Ptr& p) const
    {
        return p.mRef->mSide->body.speed();
    }
    float Class::getMaxSpeed(const Ptr& p) const
    {
        return p.mRef->mSide->body.max_speed();
    }
    ContainerStore& Class::getContainerStore(const Ptr&) const
    {
        static ContainerStore store;
        return store;
    }
    const ESM::Pathgrid* ESMStore::Pathgrids::search(const Cell&) const
    {
        const Place& p = *s_side->body.place;
        return p.has_grid ? p.grid : nullptr;
    }
    const ESM::GameSetting* ESMStore::Settings::find(std::string_view name) const
    {
        static const ESM::GameSetting chance{ { kIdleChance } };
        return name == "fIdleChanceMultiplier" ? &chance : nullptr;
    }
}

namespace MWPhysics
{
    RayCastingResult RayCastingInterface::castRay(const osg::Vec3f& from, const osg::Vec3f& to, int mask) const
    {
        const AiRay ray = mask & CollisionType_Actor ? AI_RAY_ALL
            : mask & CollisionType_Door              ? AI_RAY_DOORS
                                                     : AI_RAY_THINGS;
        return { s_side->body.place->blocked(v3(from), v3(to), ray) };
    }
}

namespace MWMechanics
{
    // The player stands in the middle of the 3x3.
    MWWorld::Ptr getPlayer()
    {
        return MWWorld::Ptr(&s_side->ref);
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
    float World::getMaxActivationDistance() const
    {
        return kActivate;
    }
    bool MechanicsManager::playAnimationGroup(const MWWorld::Ptr& p, std::string_view group, int, uint32_t)
    {
        int idle = group[4] - '0';
        s_idles++;
        return character_play_idle(&p.mRef->mSide->body.character, &s_set, AnimGroupId(ANIM_IDLE2 + idle - 2));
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
    void update_movement_speed(const MWMechanics::AiPackage& package, Side& side)
    {
        const float distance = (package.getDestination() - side.ref.mPosition.asVec3()).length();
        constexpr float decelerateDist = 512.f;
        if (distance < decelerateDist)
        {
            const float speedCoef = std::max(0.7f, 0.2f + 0.8f * distance / decelerateDist);
            side.movement.mPosition[0] *= speedCoef;
            side.movement.mPosition[1] *= speedCoef;
        }
    }

    // OpenMW's copy: AiSequence::execute with its one package, then what
    // CharacterController::update takes from the movement it asks for.
    void step_openmw(Side& side, std::unique_ptr<MWMechanics::AiPackage>& package, MWMechanics::AiState& state)
    {
        s_side = &side;
        side.put();
        MWMechanics::CharacterController controller;
        if (package->execute(MWWorld::Ptr(&side.ref), controller, state, kFrame))
        {
            package->reset();
            package = package->clone();
        }
        update_movement_speed(*package, side);
        const CharacterAsk ask{ side.movement.mPosition[0], side.movement.mPosition[1], side.movement.mRotation[2] };
        const float tilt = side.movement.mRotation[0];
        side.movement = MWMechanics::Movement();
        side.body.step(ask, tilt);
    }

    // Guar's copy.
    struct Ours
    {
        Body body;
        Wander wander;
        Dice dice;
        std::vector<uint16_t> room;
        AiWorld world{};

        explicit Ours(const Place& p)
            : body(p)
        {
            dice_seed(&dice, p.seed);
            const PathGrid* grid = p.has_grid ? &p.guar : nullptr;
            room.resize(size_t(wander_places(grid, &p.package, p.start)) + 1);
            wander_init(&wander, &p.package, p.start, room.data(), int(room.size()) - 1, &dice);
            world.ctx = const_cast<Place*>(&p);
            world.grid = grid;
            world.dice = &dice;
            world.idle_chance = kIdleChance;
            world.activate_distance = kActivate;
            world.hours_a_second = 30.0f / 3600.0f;
            world.blocked = [](void* c, V3 a, V3 b, AiRay ray) { return static_cast<Place*>(c)->blocked(a, b, ray); };
            world.door = [](void* c, V3 at, float yaw, float reach) {
                for (const auto& d : static_cast<Place*>(c)->doors)
                    if (!d.mOpen && ai_faces_door(at, yaw, { d.mPosition.pos[0], d.mPosition.pos[1], 0.0f }, reach))
                        return true;
                return false;
            };
            world.edge = [](void* c, V3 at) {
                const Place* q = static_cast<Place*>(c);
                return q->outside && ai_near_edge(at, q->cell_x, q->cell_y);
            };
            world.occupied = [](void* c, V3 at, float r) { return static_cast<Place*>(c)->occupied(at, r); };
            world.wet = [](void* c, V3 at) {
                const Place* q = static_cast<Place*>(c);
                return ai_over_water(at.z, q->ground(at.x, at.y), q->water);
            };
        }

        // Returns the idle it starts, if it does.
        int step(float dt = kFrame)
        {
            const Place& p = *body.place;
            const osg::Vec3f agent = p.agent();
            AiBody b{};
            b.position = body.at;
            b.yaw = body.yaw;
            b.pitch = body.pitch;
            b.half_x = p.half.x;
            b.half_y = p.half.y;
            b.height = p.half.z;
            b.max_speed = body.max_speed();
            b.speed = body.speed();
            b.agent_height = agent.z();
            b.agent_reach = std::max(agent.x(), std::max(agent.y(), agent.z()));
            b.opens_doors = p.kind.biped;
            b.by_z = p.swims || p.kind.flies;
            b.only_swims = p.only_swims;
            b.only_flies = p.kind.flies;
            b.idles = p.idles;
            for (int i = 2; i <= 9; i++)
                if (character_idles(&body.character, AnimGroupId(ANIM_IDLE2 + i - 2)))
                    b.idle = uint8_t(i);
            AiOrders orders;
            if (wander_step(&wander, &p.package, &world, &b, dt, &orders))
                wander_again(&wander, &dice);
            if (orders.idle)
                character_play_idle(&body.character, &s_set, AnimGroupId(ANIM_IDLE2 + orders.idle - 2));
            body.step({ orders.side, orders.forward, orders.turn }, orders.tilt, dt);
            return orders.idle;
        }
    };

    struct Totals
    {
        int places = 0, apart = 0, walks = 0, arrivals = 0, idles = 0, evasions = 0, manual = 0, doors = 0;
        int longest = 0; // steps of a path
        float off = 0.0f; // the most either was off in a step
        float steepest = 0.0f; // the most one looked up or down (radians)
        long frames = 0;
    };

    // Both copies in one place for so many frames. False once they differ.
    bool compare(const Place& p, int frames, bool verbose, Totals& t, const char* name)
    {
        make_set(p.idles);
        s_prng.seed(p.seed);
        Side omw(p);
        s_side = &omw;
        std::vector<unsigned char> idles(p.package.idles, p.package.idles + 8);
        std::unique_ptr<MWMechanics::AiPackage> package
            = std::make_unique<MWMechanics::AiWander>(p.package.distance, p.package.hours, 0, idles, true);
        MWMechanics::AiState state;
        Ours ours(p);
        t.places++;
        int was = -1, walks = 0;
        bool evading = false;
        for (int f = 0; f < frames; f++)
        {
            step_openmw(omw, package, state);
            ours.step();
            t.frames++;
            // Now and then something moves it up or down.
            if (f % 900 == 450)
            {
                const float by = float((f / 900 * 137 + 60) % 400 - 200);
                omw.body.shift(by);
                ours.body.shift(by);
            }
            const Wander& w = ours.wander;
            if (w.state != was)
            {
                walks += w.state == WANDER_WALK;
                t.manual += w.state == WANDER_WALK && w.manual;
                t.idles += w.state == WANDER_IDLE && w.idle;
                t.arrivals += was == WANDER_WALK && w.state == WANDER_CHOOSE;
                t.doors += was == WANDER_WALK && w.state == WANDER_MOVE;
                was = w.state;
            }
            t.longest = std::max(t.longest, int(w.walk.count));
            bool now = pathwalk_evading(&w.walk);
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
            if (off > kTolerance || !(check == s_prng))
            {
                printf("  %s: apart after %d frames: OpenMW's at %.3f %.3f %.3f turned %.4f %.4f, Guar's at %.3f "
                       "%.3f %.3f turned %.4f %.4f%s (Guar's state %d%s)\n",
                    name, f + 1, a.x, a.y, a.z, omw.body.yaw, omw.body.pitch, b.x, b.y, b.z, ours.body.yaw,
                    ours.body.pitch,
                    check == s_prng ? "" : ", rolls differ", w.state, w.manual ? ", manual" : "");
                t.apart++;
                t.walks += walks;
                return false;
            }
        }
        t.walks += walks;
        if (verbose)
            printf("  %s: the same for %d frames, %d walks\n", name, frames, walks);
        return true;
    }

    Place random_place(uint32_t seed);

    // What actors did in a while, whoever decided it.
    struct Did
    {
        double seconds = 0.0, far = 0.0;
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
            if (p.package.distance == 0 || (p.outside && p.start.x < float(p.cell_x * 8192 - 7000)))
                continue; // one that stays, or stands past the edge of what's loaded
            const int kind = p.kind.flies ? 3 : p.swims ? 2 : p.guar.count > 1 ? 0 : 1;
            make_set(p.idles);
            s_prng.seed(p.seed);
            Side omw(p);
            std::vector<unsigned char> idles(p.package.idles, p.package.idles + 8);
            std::unique_ptr<MWMechanics::AiPackage> package
                = std::make_unique<MWMechanics::AiWander>(p.package.distance, p.package.hours, 0, idles, true);
            MWMechanics::AiState state;
            s_idles = 0;
            watch(theirs[kind], omw.body, minutes * 60.0f, kFrame, [&] { step_openmw(omw, package, state); });
            theirs[kind].idles += s_idles;
            Ours guar(p);
            watch(ours[kind], guar.body, minutes * 60.0f, every, [&] { ours[kind].idles += guar.step(every) != 0; });
        }
        int apart = 0;
        printf("airef: OpenMW's actors, and Guar's thinking %.1f times a second (each a minute):\n", 1.0f / every);
        for (int k = 0; k < 4; k++)
        {
            const Did &a = theirs[k], &b = ours[k];
            const double pairs[3][2] = { { a.a_minute(a.walks), b.a_minute(b.walks) },
                { a.a_minute(a.far), b.a_minute(b.far) }, { a.a_minute(a.idles), b.a_minute(b.idles) } };
            const double least[3] = { 0.85, 0.9, 0.5 }, most[3] = { 1.15, 1.1, 1.1 };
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

    // Guar's grid from OpenMW's, as the converter writes it.
    void finish_grid(Place& p)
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
        p.guar.corner[0] = p.outside ? p.cell_x * 8192 : 0;
        p.guar.corner[1] = p.outside ? p.cell_y * 8192 : 0;
        p.has_grid = p.guar.count > 0;
    }

    Place random_place(uint32_t seed)
    {
        std::mt19937 g(seed);
        auto real = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(g); };
        auto whole = [&](int a, int b) { return std::uniform_int_distribution<int>(a, b)(g); };
        Place p;
        p.seed = uint32_t(whole(1, 2000000000));
        p.outside = whole(0, 1);
        if (p.outside)
        {
            p.cell_x = whole(-20, 20);
            p.cell_y = whole(-20, 20);
        }
        float cx = p.outside ? float(p.cell_x * 8192) : 0.0f, cy = p.outside ? float(p.cell_y * 8192) : 0.0f;
        // Now and then right at the edge of what's loaded.
        float mx = p.outside && whole(0, 19) == 0 ? -7900.0f : real(2000.0f, 6000.0f), my = real(2000.0f, 6000.0f);
        p.start = { cx + mx, cy + my, 0.0f };
        p.slope = whole(0, 2) == 0 ? real(-0.3f, 0.3f) : 0.0f;
        int size = whole(0, 9) == 0 ? whole(0, 1) : whole(2, 60);
        float spread = real(300.0f, 1500.0f);
        for (int i = 0; i < size; i++)
        {
            int x = int(mx + real(-spread, spread)), y = int(my + real(-spread, spread));
            p.grid->mPoints.push_back({ x, y, int(p.ground(cx + float(x), cy + float(y))) + whole(0, 30) });
        }
        // Each point to a couple of others, both ways, in no order.
        for (int i = 1; i < size; i++)
            for (int k = whole(0, 2); k >= 0; k--)
            {
                size_t a = size_t(i), b = size_t(whole(0, 5) ? whole(0, i - 1) : i - 1);
                if (whole(0, 14) == 0)
                    continue; // some points in parts of their own
                bool there = false;
                for (const auto& e : p.grid->mEdges)
                    there |= e.mV0 == a && e.mV1 == b;
                if (!there && a != b)
                {
                    p.grid->mEdges.push_back({ a, b });
                    p.grid->mEdges.push_back({ b, a });
                }
            }
        std::shuffle(p.grid->mEdges.begin(), p.grid->mEdges.end(), g);
        finish_grid(p);
        for (int i = whole(0, 12); i > 0; i--)
        {
            Circle c{ p.start.x + real(-spread, spread), p.start.y + real(-spread, spread), real(20.0f, 90.0f) };
            if (std::hypot(c.x - p.start.x, c.y - p.start.y) > c.radius + 5.0f)
                (whole(0, 2) ? p.things : p.actors).push_back(c);
        }
        for (int i = whole(0, 3); i > 0; i--)
        {
            MWWorld::LiveCellRef<ESM::Door> d;
            d.mPosition = ESM::Position{ { p.start.x + real(-spread, spread), p.start.y + real(-spread, spread), 0.0f },
                { 0.0f, 0.0f, 1.0f } };
            d.mPlaced = d.mPosition;
            if (whole(0, 2) == 0) // it stands open
            {
                d.mPosition.rot[2] += 1.5f;
                d.mOpen = true;
            }
            p.doors.push_back(d);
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
        p.kind.stride = whole(0, 2) ? 1.0f : real(0.8f, 1.4f);
        p.half = { real(10.0f, 60.0f), real(10.0f, 60.0f), real(20.0f, 90.0f) };
        const int distances[] = { 0, 128, 256, 512, 1000, 2000 };
        p.package.distance = distances[whole(0, 5)];
        p.package.hours = whole(0, 5) == 0 ? 1 : 0; // two minutes
        for (uint8_t& i : p.package.idles)
            i = uint8_t(whole(0, 1) ? whole(0, 60) : 0);
        for (int i = 2; i <= 9; i++)
            if (whole(0, 8))
                p.idles |= uint16_t(1u << i);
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
                int n, m, x, y;
                if (fscanf(f, "%d %d %d %d", &n, &m, &x, &y) != 4)
                    return 1;
                grid.outside = x != 0 || y != 0;
                grid.cell_x = x / 8192;
                grid.cell_y = y / 8192;
                for (int i = 0; i < n; i++)
                {
                    int a, b, c;
                    if (fscanf(f, "%d %d %d", &a, &b, &c) != 3)
                        return 1;
                    grid.grid->mPoints.push_back({ a, b, c });
                }
                for (int i = 0; i < m; i++)
                {
                    size_t a, b;
                    if (fscanf(f, "%zu %zu", &a, &b) != 2)
                        return 1;
                    grid.grid->mEdges.push_back({ a, b });
                }
                finish_grid(grid);
                continue;
            }
            Place p = grid; // an actor, on the same grid
            p.guar.points = p.points.data();
            p.guar.links = p.links.data();
            int biped, idles[8];
            if (fscanf(f, "%f %f %f %f %f %f %f %f %d %d %d %d %d %d %d %d %d %d %d", &p.start.x, &p.start.y, &p.start.z,
                    &p.yaw, &p.kind.walk, &p.half.x, &p.half.y, &p.half.z, &biped, &p.package.distance, &p.package.hours,
                    &idles[0], &idles[1], &idles[2], &idles[3], &idles[4], &idles[5], &idles[6], &idles[7])
                != 19)
                return 1;
            for (int i = 0; i < 8; i++)
                p.package.idles[i] = uint8_t(idles[i]);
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
    int places = 400;
    float minutes = 3.0f;
    bool verbose = false;
    const char* cases = nullptr;
    float every = 0.0f;
    uint32_t first = 1;
    for (int i = 1; i < argc; i++)
    {
        if (!strcmp(argv[i], "--places") && i + 1 < argc)
            places = atoi(argv[++i]);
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
            fprintf(stderr, "usage: airef [--places N] [--minutes M] [--seed S] [--cases FILE] [--every SECONDS] [-v]\n");
            return 2;
        }
    }
    if (every > 0.0f)
        return compare_amounts(places, minutes, first, every) != 0;
    const int frames = int(minutes * 60.0f / kFrame);
    Totals t;
    if (cases)
    {
        if (run_cases(cases, frames, verbose, t))
            return 1;
    }
    else
    {
        for (uint32_t i = 0; i < uint32_t(places); i++)
        {
            char name[32];
            snprintf(name, sizeof name, "place %u", first + i);
            compare(random_place(first + i), frames, verbose, t, name);
        }
    }
    printf("airef: %d of %d actors did the same as OpenMW's for %.0f minutes each: %d walks (%d without a grid), "
           "%d ended, %d idles, %d times stuck, %d doors turned from; the longest way %d steps; the steepest look up "
           "or down %.0f degrees; at most %.4f off\n",
        t.places - t.apart, t.places, minutes, t.walks, t.manual, t.arrivals, t.idles, t.evasions, t.doors, t.longest,
        osg::RadiansToDegrees(t.steepest), t.off);
    return t.apart != 0;
}

// Two of the functions of OpenMW's apps/openmw/mwmechanics/actors.cpp and the
// constant they use, unchanged, on their own: the rest of that file needs all
// of OpenMW. The class they belong to is tools/airef/openmw_world.hpp's.

#include "aisequence.hpp"
#include "greetingstate.hpp"
#include "steering.hpp"

namespace MWMechanics
{
    static constexpr float sUpdateHelloInterval = 0.25f; // How often (in seconds) can the greeting state update

    void Actors::updateGreetingState(const MWWorld::Ptr& actor, Actor& actorState, bool turnOnly)
    {
        const auto& actorClass = actor.getClass();
        if (!actorClass.isActor() || actor == getPlayer())
            return;

        const CreatureStats& actorStats = actorClass.getCreatureStats(actor);
        const MWMechanics::AiSequence& seq = actorStats.getAiSequence();
        const auto packageId = seq.getTypeId();

        if (seq.isInCombat() || MWBase::Environment::get().getWorld()->isSwimming(actor)
            || (packageId != AiPackageTypeId::Wander && packageId != AiPackageTypeId::Travel
                && packageId != AiPackageTypeId::None))
        {
            actorState.setTurningToPlayer(false);
            actorState.setGreetingTimer(0);
            actorState.setGreetingState(GreetingState::None);
            return;
        }

        // Morrowind plays idle2 non-stop when the actor is greeting the player.
        // It should finish naturally when the greeting ends.
        GreetingState greetingState = actorState.getGreetingState();
        if (greetingState == GreetingState::InProgress && !checkAnimationPlaying(actor, "idle2"))
            playAnimationGroup(actor, "idle2", 0, 1);

        if (actorState.isTurningToPlayer())
        {
            // Reduce the turning animation glitch by using a *HUGE* value of
            // epsilon...  TODO: a proper fix might be in either the physics or the
            // animation subsystem
            if (zTurn(actor, actorState.getAngleToPlayer(), osg::DegreesToRadians(5.f)))
            {
                actorState.setTurningToPlayer(false);
            }
        }

        if (turnOnly)
            return;

        // Play a random voice greeting if the player gets too close
        const auto& gmst = MWBase::Environment::get().getESMStore()->get<ESM::GameSetting>();
        static const int iGreetDistanceMultiplier = gmst.find("iGreetDistanceMultiplier")->mValue.getInteger();
        static const int iGreetDuration = gmst.find("iGreetDuration")->mValue.getInteger();
        static const float fGreetDistanceReset = gmst.find("fGreetDistanceReset")->mValue.getFloat();

        const float helloDistance
            = static_cast<float>(actorStats.getAiSetting(AiSetting::Hello).getModified() * iGreetDistanceMultiplier);

        const MWWorld::Ptr player = getPlayer();
        const osg::Vec3f playerPos(player.getRefData().getPosition().asVec3());
        const osg::Vec3f actorPos(actor.getRefData().getPosition().asVec3());
        const osg::Vec3f dir = playerPos - actorPos;
        const float distSquared = dir.length2();

        int greetingTimer = actorState.getGreetingTimer();
        if (greetingState == GreetingState::None)
        {
            const CreatureStats& playerStats = player.getClass().getCreatureStats(player);
            if (distSquared <= helloDistance * helloDistance && !playerStats.isDead() && !actorStats.isParalyzed()
                && !isTargetMagicallyHidden(player) && MWBase::Environment::get().getWorld()->getLOS(player, actor)
                && MWBase::Environment::get().getMechanicsManager()->awarenessCheck(player, actor))
                greetingTimer++;

            constexpr int initialDelay = 2;
            if (greetingTimer >= initialDelay)
            {
                greetingState = GreetingState::InProgress;
                if (!MWBase::Environment::get().getDialogueManager()->say(actor, ESM::RefId::stringRefId("hello")))
                    greetingState = GreetingState::Done;
                greetingTimer = 0;
            }
        }

        if (greetingState == GreetingState::InProgress)
        {
            greetingTimer++;

            static const int greetDuration = static_cast<int>(iGreetDuration / sUpdateHelloInterval);
            if (greetingTimer <= greetDuration)
                turnActorToFacePlayer(actor, actorState, dir);
            else
            {
                greetingState = GreetingState::Done;
                greetingTimer = 0;
            }
        }

        if (greetingState != GreetingState::None && distSquared >= fGreetDistanceReset * fGreetDistanceReset)
        {
            greetingState = GreetingState::None;
            greetingTimer = 0;
        }

        actorState.setGreetingTimer(greetingTimer);
        actorState.setGreetingState(greetingState);
    }

    void Actors::turnActorToFacePlayer(const MWWorld::Ptr& actor, Actor& actorState, const osg::Vec3f& dir) const
    {
        const CreatureStats& stats = actor.getClass().getCreatureStats(actor);
        if (stats.getMovementFlag(CreatureStats::Flag_ForceJump)
            || stats.getMovementFlag(CreatureStats::Flag_ForceSneak))
            return;

        auto& movementSettings = actor.getClass().getMovementSettings(actor);
        movementSettings.mPosition[1] = 0;
        movementSettings.mPosition[0] = 0;

        if (!actorState.isTurningToPlayer())
        {
            float from = dir.x();
            float to = dir.y();
            float angle = std::atan2(from, to);
            actorState.setAngleToPlayer(angle);
            double deltaAngle = Misc::normalizeAngle(angle - actor.getRefData().getPosition().rot[2]);
            if (!Settings::game().mSmoothMovement || std::abs(deltaAngle) > osg::DegreesToRadians(60.0))
                actorState.setTurningToPlayer(true);
        }
    }
}

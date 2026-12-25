// What OpenMW's AiSequence (third_party/openmw/apps/openmw/mwmechanics/
// aisequence.cpp) says about fighting and arresting, for a place where
// nobody does either: the Makefile has aicombat.hpp, aicombataction.hpp and
// aipursue.hpp include this.
#ifndef GUAR_AIREF_OPENMW_COMBAT_H
#define GUAR_AIREF_OPENMW_COMBAT_H

#include "apps/openmw/mwmechanics/typedaipackage.hpp"

namespace MWMechanics
{
    struct AiCombatStorage : AiTemporaryBase
    {
        bool isFleeing() const { return false; }
    };

    template <class T, AiPackageTypeId id>
    struct Never : TypedAiPackage<T>
    {
        static constexpr AiPackageTypeId getTypeId() { return id; }
        bool execute(const MWWorld::Ptr&, CharacterController&, AiState&, float) override { return true; }
    };
    struct AiCombat final : Never<AiCombat, AiPackageTypeId::Combat>
    {
        explicit AiCombat(const ESM::AiSequence::AiCombat*) {}
    };
    struct AiPursue final : Never<AiPursue, AiPackageTypeId::Pursue>
    {
        explicit AiPursue(const ESM::AiSequence::AiPursue*) {}
    };

    inline bool canFight(const MWWorld::Ptr&, const MWWorld::Ptr&)
    {
        return false;
    }
}

#endif

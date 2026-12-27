// The part of OpenMW its dialogue files (third_party/openmw/apps/openmw/
// mwdialogue, how much someone likes the player, and the dialogue's script
// functions) reach for, cut down to a speaker, a player and what lines ask
// about, all set by dialref.hpp's State. The compiler reads this before each of them, and it sets the
// include guards of the headers it stands in for (the Makefile makes empty
// files for those that aren't in third_party).
#ifndef GUAR_DIALREF_OPENMW_WORLD_H
#define GUAR_DIALREF_OPENMW_WORLD_H

// physref's stand-ins of the same names
#define OPENMW_MWBASE_ENVIRONMENT_H
#define OPENMW_MWWORLD_ESMSTORE_H
#define GAME_MWWORLD_PTR_H            // OpenMW's own, which tools/itemref uses
#define GAME_MWWORLD_CONTAINERSTORE_H // likewise

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <list>
#include <set>
#include <map>
#include <memory>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

#include <components/compiler/context.hpp>
#include <components/compiler/extensions.hpp>
#include <components/compiler/locals.hpp>
#include <components/debug/debuglog.hpp>
#include <components/esm/refid.hpp>
#include <components/interpreter/context.hpp>
#include <components/misc/strings/algorithm.hpp>

namespace Misc
{
    template <class T, class U>
    concept SameAsWithoutCvref = std::is_same_v<std::remove_cvref_t<T>, std::remove_cvref_t<U>>;
}

namespace ESM
{
    inline std::ostream& operator<<(std::ostream& s, const RefId& id)
    {
        return s << id.getRefIdString();
    }

    constexpr uint32_t fourCC(const char (&name)[5])
    {
        return uint32_t(uint8_t(name[0])) | uint32_t(uint8_t(name[1])) << 8 | uint32_t(uint8_t(name[2])) << 16
            | uint32_t(uint8_t(name[3])) << 24;
    }
    enum RecNameInts : uint32_t
    {
        REC_INFO = fourCC("INFO"),
        REC_DIAL = fourCC("DIAL"),
        REC_NPC_ = fourCC("NPC_"),
        REC_CREA = fourCC("CREA"),
        REC_QUES = fourCC("QUES"),
        REC_JOUR = fourCC("JOUR"),
        REC_DIAS = fourCC("DIAS"),
    };
    constexpr uint32_t SREC_NAME = fourCC("NAME"), SREC_DELE = fourCC("DELE");

    struct Name
    {
        uint32_t mValue = 0;
        uint32_t toInt() const { return mValue; }
    };

    // Reads one record's subrecords, as ESM::ESMReader does for OpenMW's loaders.
    class ESMReader
    {
        const uint8_t* mAt;
        const uint8_t* mEnd;
        const uint8_t* mData = nullptr; // the subrecord's whose name was read last
        uint32_t mName = 0, mSize = 0;

        uint32_t u32(const uint8_t* p) const
        {
            uint32_t v;
            std::memcpy(&v, p, 4);
            return v;
        }

    public:
        ESMReader(const uint8_t* data, size_t size)
            : mAt(data)
            , mEnd(data + size)
        {
        }
        bool hasMoreSubs() const { return mEnd - mAt >= 8; }
        void getSubName()
        {
            if (!hasMoreSubs())
                throw std::runtime_error("no more subrecords");
            mName = u32(mAt);
            mSize = u32(mAt + 4);
            mData = mAt + 8;
            mAt = mData + mSize;
        }
        Name retSubName() const { return { mName }; }
        uint32_t size() const { return mSize; }
        const uint8_t* data() const { return mData; }
        std::string getHString() const
        {
            const char* text = reinterpret_cast<const char*>(mData);
            return std::string(text, strnlen(text, mSize));
        }
        RefId getRefId() const { return RefId::stringRefId(getHString()); }
        RefId getHNRefId(const char* name)
        {
            getSubName();
            if (mName != fourCC({ name[0], name[1], name[2], name[3], 0 }))
                fail(std::string("expected ") + name);
            return getRefId();
        }
        std::string getHNString(const char* name) { return getHNRefId(name).getRefIdString(); }
        void skipHSub() const {}
        [[noreturn]] void fail(const std::string& why) const { throw std::runtime_error(why); }

        template <class T>
        void getSubComposite(T& value)
        {
            const uint8_t* p = mData;
            decompose(value, [&](auto&... fields) { ((std::memcpy(&fields, p, sizeof fields), p += sizeof fields), ...); });
        }
    };

    // Nothing is written here.
    class ESMWriter
    {
    public:
        void startRecord(uint32_t) {}
        void endRecord(uint32_t) {}
        void writeHNCRefId(const char*, const RefId&) {}
        void writeHNOCRefId(const char*, const RefId&) {}
        void writeHNString(const char*, std::string_view, size_t = 0) {}
        void writeHNOString(const char*, std::string_view) {}
        void writeHNOCString(const char*, std::string_view) {}
        template <class T>
        void writeNamedComposite(const char*, const T&)
        {
        }
        template <class T>
        void writeHNT(const char*, const T&)
        {
        }
    };

    // Saved games' records.
    struct QuestState
    {
        RefId mTopic;
        int32_t mState = 0;
        unsigned char mFinished = 0;
        void load(ESMReader&) {}
        void save(ESMWriter&) const {}
    };
    struct JournalEntry
    {
        enum Type
        {
            Type_Journal,
            Type_Topic,
            Type_Quest
        };
        int32_t mType = 0;
        RefId mTopic, mInfo;
        std::string mText, mActorName;
        int32_t mDay = 0, mMonth = 0, mDayOfMonth = 0;
        void load(ESMReader&) {}
        void save(ESMWriter&) const {}
    };
    struct DialogueState
    {
        std::vector<RefId> mKnownTopics;
        std::map<RefId, std::map<RefId, int>> mChangedFactionReaction;
        void load(ESMReader&) {}
        void save(ESMWriter&) const {}
    };

    enum VarType
    {
        VT_Unknown,
        VT_None,
        VT_Short,
        VT_Int,
        VT_Long,
        VT_Float,
        VT_String
    };

    // The value after a line's condition: INTV or FLTV (ESM::Variant, for Format_Info).
    class Variant
    {
        VarType mType = VT_None;
        int32_t mInt = 0;
        float mFloat = 0.f;

    public:
        enum Format
        {
            Format_Global,
            Format_Gmst,
            Format_Info,
            Format_Local
        };
        Variant() = default;
        explicit Variant(int32_t v)
            : mType(VT_Int)
            , mInt(v)
        {
        }
        explicit Variant(float v)
            : mType(VT_Float)
            , mFloat(v)
        {
        }
        VarType getType() const { return mType; }
        void setType(VarType type) { mType = type; }
        int32_t getInteger() const { return mInt; }
        float getFloat() const { return mFloat; }
        void read(ESMReader& esm, Format)
        {
            esm.getSubName();
            if (esm.retSubName().toInt() == fourCC("INTV"))
            {
                mType = VT_Int;
                std::memcpy(&mInt, esm.data(), 4);
            }
            else if (esm.retSubName().toInt() == fourCC("FLTV"))
            {
                mType = VT_Float;
                std::memcpy(&mFloat, esm.data(), 4);
            }
            else
                esm.fail("a condition without a value");
        }
        void write(ESMWriter&, Format) const {}
    };

    struct Attribute
    {
        // Their numbers as IDs: "a0" to "a7"; the skills' "s0" to "s26".
        static inline const RefId Personality = RefId::stringRefId("a6");
        static inline const RefId Luck = RefId::stringRefId("a7");
        static RefId indexToRefId(int i)
        {
            return i < 0 || i > 7 ? RefId() : RefId::stringRefId("a" + std::to_string(i));
        }
    };
    struct Skill
    {
        enum UseType
        {
            Speechcraft_Success,
            Speechcraft_Fail
        };
        static inline const RefId Mercantile = RefId::stringRefId("s24");
        static inline const RefId Speechcraft = RefId::stringRefId("s25");
        static RefId indexToRefId(int i)
        {
            return i < 0 || i > 26 ? RefId() : RefId::stringRefId("s" + std::to_string(i));
        }
    };
    struct MagicEffect
    {
        enum Effect
        {
            Corprus,
            Vampirism,
            Charm
        };
    };

    struct NPC
    {
        static constexpr uint32_t sRecordId = REC_NPC_;
        enum Flags
        {
            Female = 1
        };
        RefId mId, mRace, mClass, mFaction, mScript;
        int mFlags = 0;
        int mLevel = 0, mReputation = 0, mRank = -1;
        bool isMale() const { return (mFlags & Female) == 0; }
        int getFactionRank() const { return mFaction.empty() ? -1 : mRank; }
    };
    struct Creature
    {
        static constexpr uint32_t sRecordId = REC_CREA;
    };

    struct Faction
    {
        struct RankData
        {
            int32_t mAttribute1, mAttribute2, mPrimarySkill, mFavouredSkill, mFactReputation;
        };
        RefId mId;
        std::string mName;
        std::vector<std::string> mRanks;
        std::map<RefId, int> mReactions;
        struct
        {
            std::vector<RefId> mAttribute;
            std::vector<RankData> mRankData;
            std::vector<RefId> mSkills;
        } mData;
    };

    struct GameSetting
    {
        struct Value
        {
            float mFloat = 0.f;
            std::string mString;
            float getFloat() const { return mFloat; }
            const std::string& getString() const { return mString; }
        } mValue;
    };
}

template <>
struct std::hash<ESM::RefId>
{
    size_t operator()(const ESM::RefId& id) const noexcept
    {
        size_t h = 0;
        for (const char c : id.getRefIdString())
            h = h * 31 + static_cast<unsigned char>(Misc::StringUtils::toLower(c));
        return h;
    }
};

// What the game's own esmstore.hpp brings in.
#include <components/esm3/loaddial.hpp>

struct State; // dialref.hpp: the game as both sides have it

namespace Settings
{
    struct GUISettings
    {
        bool mSubtitles = false;
    };
    struct GameSettings
    {
        bool mBarterDispositionChangeIsPermanent = false;
    };
    inline GUISettings gui()
    {
        return {};
    }
    inline GameSettings game()
    {
        return {};
    }
}

namespace VFS::Path
{
    struct Normalized
    {
        explicit Normalized(std::string_view) {}
    };
}

namespace Misc::ResourceHelpers
{
    inline std::string_view correctSoundPath(const VFS::Path::Normalized&)
    {
        return {};
    }
}

namespace Translation
{
    // Of a translated game: these have none.
    class Storage
    {
    public:
        std::string_view topicStandardForm(std::string_view phrase) const { return phrase; }
        std::string_view topicKeyword(std::string_view phrase) const { return phrase; }
    };
}

namespace MWScript
{
    struct Locals
    {
        std::vector<short> mShorts;
        std::vector<int> mLongs;
        std::vector<float> mFloats;
        bool mEmpty = true;
        bool isEmpty() const { return mEmpty; }
        bool hasVar(const ESM::RefId&, std::string_view) const { return false; }
    };
}

namespace MWWorld
{
    class Class;
    struct CellStore
    {
        std::string mName;
    };
    struct CellRef
    {
        ESM::RefId mRefId;
        const ESM::RefId& getRefId() const { return mRefId; }
    };
    struct RefData
    {
        MWScript::Locals mLocals;
        bool isEnabled() const { return true; }
        const MWScript::Locals& getLocals() const { return mLocals; }
    };
    template <class T>
    struct LiveCellRef
    {
        const T* mBase = nullptr;
    };

    // The player, the speaker, whom they fight, or something worn.
    struct Thing
    {
        uint32_t mType = 0;
        CellRef mCellRef;
        RefData mRefData;
        LiveCellRef<ESM::NPC> mNpc;
        const CellStore* mCell = nullptr;
        int mValue = 0;
        const State* mState = nullptr;
        bool mPlayer = false, mWerewolf = false;
    };

    class Ptr
    {
        const Thing* mThing = nullptr;

    public:
        Ptr() = default;
        explicit Ptr(const Thing* thing)
            : mThing(thing)
        {
        }
        bool isEmpty() const { return mThing == nullptr; }
        bool operator==(const Ptr& other) const { return mThing == other.mThing; }
        uint32_t getType() const { return mThing->mType; }
        const Class& getClass() const;
        const CellRef& getCellRef() const { return mThing->mCellRef; }
        const RefData& getRefData() const { return mThing->mRefData; }
        const CellStore* getCell() const { return mThing->mCell; }
        const Thing* thing() const { return mThing; }
        // OpenMW's takes it as a pointer it could write through.
        template <class T>
        LiveCellRef<ESM::NPC>* get() const
        {
            static_assert(std::is_same_v<T, ESM::NPC>);
            return const_cast<LiveCellRef<ESM::NPC>*>(&mThing->mNpc);
        }
    };
    using ConstPtr = Ptr;

    struct Globals
    {
        static constexpr std::string_view sDaysPassed = "dayspassed", sMonth = "month", sDay = "day";
    };

    struct ContainerStore
    {
        static inline const ESM::RefId sGoldId = ESM::RefId::stringRefId("gold_001");
        void add(const ESM::RefId&, int) {}
        void remove(const ESM::RefId&, int) {}
        int count(const ESM::RefId& id) const;
    };
    // What the player wears: one thing, worth it all.
    struct ConstContainerStoreIterator
    {
        Ptr mPtr;
        const Ptr* operator->() const { return &mPtr; }
        const Ptr& operator*() const { return mPtr; }
        bool operator==(const ConstContainerStoreIterator& o) const { return mPtr.thing() == o.mPtr.thing(); }
    };
    struct InventoryStore
    {
        const Thing* mWorn;
        ConstContainerStoreIterator getSlot(int slot) const { return { slot == 3 ? Ptr(mWorn) : Ptr() }; }
        ConstContainerStoreIterator end() const { return {}; }
    };
}

namespace MWMechanics
{
    enum class AiSetting
    {
        Hello = 0,
        Fight = 1,
        Flee = 2,
        Alarm = 3
    };
    enum class DrawState
    {
        Nothing,
        Weapon
    };

    template <class T>
    struct Stat
    {
        T mBase{}, mModified{};
        T getBase() const { return mBase; }
        T getModified(bool = true) const { return mModified; }
    };
    struct DynamicStat
    {
        float mCurrent = 0.f, mMost = 0.f;
        float getCurrent() const { return mCurrent; }
        float getRatio() const { return mMost == 0.f ? 0.f : mCurrent / mMost; }
    };
    struct EffectParam
    {
        float mMagnitude = 0.f;
        float getMagnitude() const { return mMagnitude; }
    };
    struct MagicEffects
    {
        float mCorprus = 0.f, mVampirism = 0.f, mCharm = 0.f;
        EffectParam getOrDefault(ESM::MagicEffect::Effect effect) const
        {
            return { effect == ESM::MagicEffect::Corprus ? mCorprus
                    : effect == ESM::MagicEffect::Vampirism ? mVampirism
                                                            : mCharm };
        }
    };
    struct AiSequence
    {
        const MWWorld::Thing* mTarget = nullptr;
        bool getCombatTarget(MWWorld::Ptr& target) const
        {
            target = MWWorld::Ptr(mTarget);
            return mTarget != nullptr;
        }
    };

    struct NpcStats
    {
        Stat<float> mAttributes[8], mSkills[27];
        Stat<int> mAiSettings[4];
        DynamicStat mDynamic[3]; // health, magicka, fatigue
        float mFatigueTerm = 1.f;
        int mLevel = 1, mReputation = 0, mBounty = 0, mWerewolfKills = 0, mFriendlyHits = 0, mBaseDisposition = 0;
        bool mTalked = false;
        bool mCommonDisease = false, mBlightDisease = false, mWerewolf = false, mAlarmed = false, mAttacked = false;
        DrawState mDrawState = DrawState::Nothing;
        MagicEffects mEffects;
        AiSequence mSequence;
        std::map<ESM::RefId, int> mFactions, mFactionReputation;
        std::map<ESM::RefId, bool> mExpelled;

        static int number(const ESM::RefId& id) { return std::atoi(id.getRefIdString().c_str() + 1); }
        const Stat<float>& getAttribute(const ESM::RefId& id) const { return mAttributes[number(id)]; }
        const Stat<float>& getSkill(const ESM::RefId& id) const { return mSkills[number(id)]; }
        const Stat<int>& getAiSetting(AiSetting s) const { return mAiSettings[static_cast<int>(s)]; }
        void setAiSetting(AiSetting s, int v)
        {
            mAiSettings[static_cast<int>(s)].mBase = mAiSettings[static_cast<int>(s)].mModified = v;
        }
        const DynamicStat& getHealth() const { return mDynamic[0]; }
        const DynamicStat& getDynamic(int i) const { return mDynamic[i]; }
        float getFatigueTerm() const { return mFatigueTerm; }
        const MagicEffects& getMagicEffects() const { return mEffects; }
        const AiSequence& getAiSequence() const { return mSequence; }
        int getLevel() const { return mLevel; }
        int getReputation() const { return mReputation; }
        int getBounty() const { return mBounty; }
        int getWerewolfKills() const { return mWerewolfKills; }
        int getFriendlyHits() const { return mFriendlyHits; }
        int getBaseDisposition() const { return mBaseDisposition; }
        void setBaseDisposition(int v) { mBaseDisposition = v; }
        void setReputation(int v) { mReputation = v; }
        bool hasTalkedToPlayer() const { return mTalked; }
        void talkedToPlayer() { mTalked = true; }
        bool isDead() const { return false; }
        bool getKnockedDown() const { return false; }
        int getCrimeDispositionModifier() const { return 0; }
        bool hasCommonDisease() const { return mCommonDisease; }
        bool hasBlightDisease() const { return mBlightDisease; }
        bool isWerewolf() const { return mWerewolf; }
        bool isAlarmed() const { return mAlarmed; }
        bool getAttacked() const { return mAttacked; }
        DrawState getDrawState() const { return mDrawState; }
        const std::map<ESM::RefId, int>& getFactionRanks() const { return mFactions; }
        bool isInFaction(const ESM::RefId& id) const { return mFactions.count(id) != 0; }
        int getFactionRank(const ESM::RefId& id) const
        {
            auto it = mFactions.find(id);
            return it == mFactions.end() ? -1 : it->second;
        }
        int getFactionReputation(const ESM::RefId& id) const
        {
            auto it = mFactionReputation.find(id);
            return it == mFactionReputation.end() ? 0 : it->second;
        }
        bool getExpelled(const ESM::RefId& id) const
        {
            auto it = mExpelled.find(id);
            return it != mExpelled.end() && it->second;
        }
        bool hasSkillsForRank(const ESM::RefId& factionId, int rank) const; // below
    };
    using CreatureStats = NpcStats;

    MWWorld::Ptr getPlayer();
    bool isAggressive(const MWWorld::Ptr& actor, const MWWorld::Ptr& target);
}

namespace MWWorld
{
    class Class
    {
    public:
        bool isNpc() const { return mNpc; }
        bool isActor() const { return true; }
        std::string getName(const Ptr& ptr) const { return ptr.getCellRef().getRefId().getRefIdString(); }
        void skillUsageSucceeded(const Ptr&, const ESM::RefId&, int) const {}
        ESM::RefId getPrimaryFaction(const Ptr& ptr) const { return mNpc ? ptr.get<ESM::NPC>()->mBase->mFaction : ESM::RefId(); }
        int getPrimaryFactionRank(const Ptr& ptr) const { return mNpc ? ptr.get<ESM::NPC>()->mBase->getFactionRank() : -1; }
        const ESM::RefId& getScript(const Ptr& ptr) const { return ptr.get<ESM::NPC>()->mBase->mScript; }
        MWMechanics::NpcStats& getNpcStats(const Ptr& ptr) const;
        MWMechanics::NpcStats& getCreatureStats(const Ptr& ptr) const { return getNpcStats(ptr); }
        ContainerStore& getContainerStore(const Ptr&) const
        {
            static ContainerStore store;
            return store;
        }
        InventoryStore getInventoryStore(const Ptr& ptr) const;
        int getValue(const Ptr& ptr) const { return ptr.thing()->mValue; }
        bool mNpc = false;
    };
    inline const Class& Ptr::getClass() const
    {
        static const Class npc{ .mNpc = true }, other{ .mNpc = false };
        return mThing->mType == ESM::REC_NPC_ ? npc : other;
    }
}

namespace MWWorld
{
    template <class T>
    struct Store
    {
        const T* find(const ESM::RefId& id) const;
        const T* find(std::string_view id) const { return find(ESM::RefId::stringRefId(id)); }
        const T* search(const ESM::RefId& id) const;

        // The dialogues in the order of their IDs.
        struct Iterator
        {
            std::map<ESM::RefId, T>::const_iterator mAt;
            const T& operator*() const { return mAt->second; }
            Iterator& operator++()
            {
                ++mAt;
                return *this;
            }
            bool operator!=(const Iterator& other) const { return mAt != other.mAt; }
        };
        Iterator begin() const;
        Iterator end() const;
        bool getKeywordSearchModFlag() const { return false; }
    };
    template <>
    const ESM::Faction* Store<ESM::Faction>::find(const ESM::RefId& id) const;
    template <>
    const ESM::Dialogue* Store<ESM::Dialogue>::find(const ESM::RefId& id) const;
    template <>
    const ESM::GameSetting* Store<ESM::GameSetting>::find(const ESM::RefId& id) const;
    template <>
    const ESM::Dialogue* Store<ESM::Dialogue>::search(const ESM::RefId& id) const;
    template <>
    Store<ESM::Dialogue>::Iterator Store<ESM::Dialogue>::begin() const;
    template <>
    Store<ESM::Dialogue>::Iterator Store<ESM::Dialogue>::end() const;
    struct ESMStore
    {
        template <class T>
        const Store<T>& get() const
        {
            static const Store<T> store;
            return store;
        }
    };
}

// OpenMW's own: what DialogueManager and Journal are to the others.
#include "mwbase/dialoguemanager.hpp"
#include "mwbase/journal.hpp"

namespace MWGui
{
    enum GuiMode
    {
        GM_Dialogue
    };
}

namespace Misc::Rng
{
    struct Generator
    {
    };
    int roll0to99(Generator&);
}

namespace MyGUI
{
    // Fills "#{name}" in with the game setting: here a setting is its name.
    struct LanguageManager
    {
        static LanguageManager& getInstance()
        {
            static LanguageManager manager;
            return manager;
        }
        std::string replaceTags(std::string_view line) const { return std::string(line.substr(2, line.size() - 3)); }
    };
}

namespace MWWorld
{
    struct DateTimeManager
    {
        std::string_view getMonthName(int month) const // its table of settings
        {
            static constexpr std::string_view names[]
                = { "sMonthMorningstar", "sMonthSunsdawn", "sMonthFirstseed", "sMonthRainshand", "sMonthSecondseed",
                      "sMonthMidyear", "sMonthSunsheight", "sMonthLastseed", "sMonthHeartfire", "sMonthFrostfall",
                      "sMonthSunsdusk", "sMonthEveningstar" };
            return month < 0 || month >= 12 ? std::string_view() : names[month];
        }
    };
}

namespace MWBase
{
    struct World
    {
        const MWWorld::DateTimeManager* getTimeManager() const
        {
            static const MWWorld::DateTimeManager manager;
            return &manager;
        }
        std::string_view getCellName(const MWWorld::CellStore* cell) const { return cell->mName; }
        bool isCellExterior() const;
        bool isCellQuasiExterior() const;
        char getGlobalVariableType(std::string_view name) const;
        float getGlobalFloat(std::string_view name) const;
        int getGlobalInt(std::string_view name) const { return static_cast<int>(getGlobalFloat(name)); }
        void updateDialogueGlobals() const {}
        bool isSwimming(const MWWorld::Ptr&) const { return false; }
        MWWorld::Ptr getPlayerPtr() const { return MWMechanics::getPlayer(); }
        int getCurrentWeatherScriptId() const;
        Misc::Rng::Generator& getPrng() const;
    };
    // What comes up on the screen: dialref.hpp's State keeps it.
    struct WindowManager
    {
        void messageBox(std::string_view message) const;
        void pushGuiMode(MWGui::GuiMode mode, const MWWorld::Ptr& ptr) const;
        const Translation::Storage& getTranslationDataStorage() const
        {
            static const Translation::Storage storage;
            return storage;
        }
    };
    struct LuaManager
    {
        template <class... T>
        void onDialogueResponse(T&&...) const
        {
        }
        void questUpdated(const ESM::RefId&, int) const {}
    };
    struct SoundManager
    {
        bool sayActive(const MWWorld::Ptr&) const { return false; }
        void say(const MWWorld::Ptr&, std::string_view) const {}
    };
    struct MechanicsManager
    {
        enum PersuasionType
        {
            PT_Admire,
            PT_Intimidate,
            PT_Taunt,
            PT_Bribe10,
            PT_Bribe100,
            PT_Bribe1000
        };
        int getDerivedDisposition(const MWWorld::Ptr& ptr, bool clamp = true) const;
        void getPersuasionDispositionChange(
            const MWWorld::Ptr& npc, PersuasionType type, bool& success, int& tempChange, int& permChange) const;
        int countDeaths(const ESM::RefId& id) const;
        bool awarenessCheck(const MWWorld::Ptr&, const MWWorld::Ptr&) const;
    };
    struct ScriptManager
    {
        const Compiler::Locals& getLocals(const ESM::RefId& script) const;
    };
    struct Environment
    {
        static Environment& get()
        {
            static Environment environment;
            return environment;
        }
        World mWorld;
        Journal* mJournal = nullptr; // set by dialref.cpp and talks.cpp
        DialogueManager* mDialogue = nullptr;
        MechanicsManager mMechanics;
        ScriptManager mScripts;
        WindowManager mWindows;
        LuaManager mLua;
        SoundManager mSound;
        MWWorld::ESMStore mStore;
        World* getWorld() { return &mWorld; }
        Journal* getJournal() { return mJournal; }
        MechanicsManager* getMechanicsManager() { return &mMechanics; }
        DialogueManager* getDialogueManager() { return mDialogue; }
        WindowManager* getWindowManager() { return &mWindows; }
        LuaManager* getLuaManager() { return &mLua; }
        SoundManager* getSoundManager() { return &mSound; }
        ScriptManager* getScriptManager() { return &mScripts; }
        MWWorld::ESMStore* getESMStore() { return &mStore; }
    };
}

namespace Interpreter
{
    class Interpreter;
    class Runtime;
}

namespace MWScript
{
    // Compiles a result as the game would, by the names in the made-up one.
    class CompilerContext : public Compiler::Context
    {
    public:
        enum Type
        {
            Type_Full,
            Type_Dialogue,
            Type_Console
        };
        explicit CompilerContext(Type) {}
        bool canDeclareLocals() const override { return false; }
        char getGlobalType(const std::string& name) const override
        {
            return MWBase::Environment::get().getWorld()->getGlobalVariableType(name);
        }
        std::pair<char, bool> getMemberType(const std::string& name, const ESM::RefId& id) const override;
        bool isId(const ESM::RefId& name) const override;
    };

    // What a result runs with: talks.cpp.
    class InterpreterContext : public Interpreter::Context
    {
        Locals* mLocals;
        MWWorld::Ptr mReference;

    public:
        InterpreterContext(const Locals* locals, const MWWorld::Ptr& reference)
            : mLocals(const_cast<Locals*>(locals)) // OpenMW's RefData gives one to write to
            , mReference(reference)
        {
        }
        const MWWorld::Ptr& getReference() const { return mReference; }
        ESM::RefId getTarget() const override { return {}; }
        int getLocalShort(int index) const override { return mLocals->mShorts.at(index); }
        int getLocalLong(int index) const override { return mLocals->mLongs.at(index); }
        float getLocalFloat(int index) const override { return mLocals->mFloats.at(index); }
        void setLocalShort(int index, int value) override { mLocals->mShorts.at(index) = static_cast<short>(value); }
        void setLocalLong(int index, int value) override { mLocals->mLongs.at(index) = value; }
        void setLocalFloat(int index, float value) override { mLocals->mFloats.at(index) = value; }
        using Interpreter::Context::messageBox;
        void messageBox(std::string_view message, const std::vector<std::string>& buttons) override;
        void report(const std::string&) override {}
        int getGlobalShort(std::string_view name) const override;
        int getGlobalLong(std::string_view name) const override { return getGlobalShort(name); }
        float getGlobalFloat(std::string_view name) const override;
        void setGlobalShort(std::string_view name, int value) override;
        void setGlobalLong(std::string_view name, int value) override { setGlobalShort(name, value); }
        void setGlobalFloat(std::string_view name, float value) override;
        std::vector<std::string> getGlobals() const override { return {}; }
        char getGlobalType(std::string_view name) const override
        {
            return MWBase::Environment::get().getWorld()->getGlobalVariableType(name);
        }
        std::string getActionBinding(std::string_view) const override { return "None"; }
        std::string_view getActorName() const override { return "The Speaker"; }
        std::string_view getNPCRace() const override { return "Their Race"; }
        std::string_view getNPCClass() const override { return "Their Class"; }
        std::string_view getNPCFaction() const override { return "Their Faction"; }
        std::string_view getNPCRank() const override { return "Their Rank"; }
        std::string_view getPCName() const override { return "The Player"; }
        std::string_view getPCRace() const override { return "Your Race"; }
        std::string_view getPCClass() const override { return "Your Class"; }
        std::string_view getPCRank() const override { return "Your Rank"; }
        std::string_view getPCNextRank() const override { return "Next Rank"; }
        int getPCBounty() const override { return 0; }
        std::string_view getCurrentCellName() const override { return "Here"; }
        int getMemberShort(ESM::RefId, std::string_view, bool) const override { return 0; }
        int getMemberLong(ESM::RefId, std::string_view, bool) const override { return 0; }
        float getMemberFloat(ESM::RefId, std::string_view, bool) const override { return 0.f; }
        void setMemberShort(ESM::RefId, std::string_view, int, bool) override {}
        void setMemberLong(ESM::RefId, std::string_view, int, bool) override {}
        void setMemberFloat(ESM::RefId, std::string_view, float, bool) override {}
    };

    // Whom a function is about: whoever says it, or someone named, who isn't here.
    struct ImplicitRef
    {
        static constexpr bool implicit = true;
        MWWorld::Ptr operator()(::Interpreter::Runtime& runtime, bool required = true, bool activeOnly = false) const;
    };
    struct ExplicitRef
    {
        static constexpr bool implicit = false;
        MWWorld::Ptr operator()(::Interpreter::Runtime& runtime, bool required = true, bool activeOnly = false) const;
    };

    void installOpcodes(Interpreter::Interpreter& interpreter);
    namespace Dialogue
    {
        void installOpcodes(Interpreter::Interpreter& interpreter);
    }
}

namespace MWMechanics
{
    // Of mechanicsmanagerimp.hpp, for mechanicsmanager_disposition.cpp.
    struct MechanicsManager : MWBase::MechanicsManager
    {
        int getDerivedDisposition(const MWWorld::Ptr& ptr, bool clamp = true);
        void getPersuasionDispositionChange(
            const MWWorld::Ptr& npc, PersuasionType type, bool& success, int& tempChange, int& permChange);
    };

    // NpcStats::hasSkillsForRank (apps/openmw/mwmechanics/npcstats.cpp), as it is there.
    inline bool NpcStats::hasSkillsForRank(const ESM::RefId& factionId, int rank) const
    {
        const ESM::Faction& faction = *MWBase::Environment::get().getESMStore()->get<ESM::Faction>().find(factionId);

        const ESM::Faction::RankData& rankData = faction.mData.mRankData.at(rank);

        std::vector<int> skills;

        for (const ESM::RefId& id : faction.mData.mSkills)
        {
            if (!id.empty())
                skills.push_back(static_cast<int>(getSkill(id).getBase()));
        }

        if (skills.empty())
            return true;

        std::sort(skills.begin(), skills.end());

        std::vector<int>::const_reverse_iterator iter = skills.rbegin();

        if (*iter < rankData.mPrimarySkill)
            return false;

        if (skills.size() < 2)
            return true;

        iter++;
        if (*iter < rankData.mFavouredSkill)
            return false;

        if (skills.size() < 3)
            return true;

        iter++;
        if (*iter < rankData.mFavouredSkill)
            return false;

        return true;
    }
}

#endif

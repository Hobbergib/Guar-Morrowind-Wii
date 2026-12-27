// The part of OpenMW its container store, levelled lists and item functions
// (third_party/openmw/apps/openmw/) reach for, cut down to records of items,
// lists and those who hold them, and what's placed of these. The compiler
// reads this before each of them, and it sets the include guards of the
// headers it stands in for (the Makefile makes empty files for those that
// aren't in third_party).
#ifndef GUAR_ITEMREF_OPENMW_WORLD_H
#define GUAR_ITEMREF_OPENMW_WORLD_H

// physref's stand-ins of the same names
#define OPENMW_MWBASE_ENVIRONMENT_H
#define OPENMW_MWWORLD_ESMSTORE_H

#include <any>
#include <deque>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <components/compiler/context.hpp>
#include <components/debug/debuglog.hpp>
#include <components/esm/refid.hpp>
#include <components/interpreter/context.hpp>
#include <components/misc/rng.hpp>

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
        REC_ACTI = fourCC("ACTI"),
        REC_ALCH = fourCC("ALCH"),
        REC_APPA = fourCC("APPA"),
        REC_ARMO = fourCC("ARMO"),
        REC_BOOK = fourCC("BOOK"),
        REC_CLOT = fourCC("CLOT"),
        REC_CONT = fourCC("CONT"),
        REC_CREA = fourCC("CREA"),
        REC_INGR = fourCC("INGR"),
        REC_LEVC = fourCC("LEVC"),
        REC_LEVI = fourCC("LEVI"),
        REC_LIGH = fourCC("LIGH"),
        REC_LOCK = fourCC("LOCK"),
        REC_MISC = fourCC("MISC"),
        REC_NPC_ = fourCC("NPC_"),
        REC_PROB = fourCC("PROB"),
        REC_REPA = fourCC("REPA"),
        REC_WEAP = fourCC("WEAP"),
    };

    struct Skill
    {
        static inline const RefId HeavyArmor = RefId::stringRefId("heavyarmor"),
                                  MediumArmor = RefId::stringRefId("mediumarmor"),
                                  LightArmor = RefId::stringRefId("lightarmor");
    };

    // An item of any kind, with what the store asks about it.
    template <RecNameInts Rec>
    struct Item
    {
        static constexpr RecNameInts sRecordId = Rec;
        RefId mId, mScript;
        std::string mName;
        struct
        {
            float mWeight = 0.f;
            int mValue = 0;
            RefId mType;
        } mData;
        static int refIdToIndex(const RefId&) { return 0; } // a weapon's
    };
    using Potion = Item<REC_ALCH>;
    using Apparatus = Item<REC_APPA>;
    using Armor = Item<REC_ARMO>;
    using Book = Item<REC_BOOK>;
    using Clothing = Item<REC_CLOT>;
    using Ingredient = Item<REC_INGR>;
    using Light = Item<REC_LIGH>;
    using Lockpick = Item<REC_LOCK>;
    using Miscellaneous = Item<REC_MISC>;
    using Probe = Item<REC_PROB>;
    using Repair = Item<REC_REPA>;
    using Weapon = Item<REC_WEAP>;

    // loadlevlist.hpp's
    struct LevelledListBase
    {
        int32_t mFlags = 0;
        unsigned char mChanceNone = 0;
        RefId mId, mScript;
        std::string mName;
        struct LevelItem
        {
            RefId mId;
            uint16_t mLevel;
        };
        std::vector<LevelItem> mList;
    };
    struct CreatureLevList : LevelledListBase
    {
        static constexpr RecNameInts sRecordId = REC_LEVC;
        enum Flags
        {
            AllLevels = 0x01
        };
    };
    struct ItemLevList : LevelledListBase
    {
        static constexpr RecNameInts sRecordId = REC_LEVI;
        enum Flags
        {
            Each = 0x01,
            AllLevels = 0x02
        };
    };

    // loadcont.hpp's
    struct ContItem
    {
        int32_t mCount{ 0 };
        RefId mItem;
    };
    struct InventoryList
    {
        std::vector<ContItem> mList;
    };
    template <RecNameInts Rec>
    struct Holder
    {
        static constexpr RecNameInts sRecordId = Rec;
        RefId mId, mScript;
        std::string mName;
        InventoryList mInventory;
    };
    using Container = Holder<REC_CONT>;
    using Creature = Holder<REC_CREA>;
    using NPC = Holder<REC_NPC_>;
    using Activator = Holder<REC_ACTI>;

    // Nothing here is enchanted.
    struct Enchantment
    {
        enum Type
        {
            CastOnce,
            WhenStrikes,
            WhenUsed
        };
        struct
        {
            int mType = 0;
        } mData;
    };

    struct Position
    {
        float pos[3], rot[3];
    };
    struct FormId
    {
        std::string toString() const { return {}; }
    };
    using RefNum = FormId;
    struct CellRef
    {
        RefId mRefID;
    };
    inline CellRef makeBlankCellRef()
    {
        return {};
    }
    // Saved games'.
    struct ObjectState
    {
        CellRef mRef;
    };
    struct InventoryState
    {
        std::vector<ObjectState> mItems;
        std::map<uint32_t, int32_t> mEquipmentSlots;
        std::optional<uint32_t> mSelectedEnchantItem;
    };
}

namespace MWWorld
{
    class Class;
    class ContainerStore;
    class CellStore
    {
    };

    class CellRef
    {
        ESM::RefId mRefId, mSoul;
        int mCount = 1;

    public:
        CellRef() = default;
        explicit CellRef(const ESM::RefId& id)
            : mRefId(id)
        {
        }
        const ESM::RefId& getRefId() const { return mRefId; }
        int getCount(bool absolute = true) const { return absolute ? std::abs(mCount) : mCount; }
        void setCount(int count) { mCount = count; }
        const ESM::RefId& getSoul() const { return mSoul; }
        float getEnchantmentCharge() const { return -1.f; }
        ESM::RefNum getRefNum() const { return {}; }
        void unsetRefNum() {}
        void setPosition(const ESM::Position&) {}
        void setOwner(const ESM::RefId&) {}
        void resetGlobalVariable() {}
        void setFaction(const ESM::RefId&) {}
        void setFactionRank(int) {}
    };
    struct Locals
    {
        void setVarByInt(const ESM::RefId&, std::string_view, int) {}
    };
    // CustomData, of which someone's things are all there is here.
    struct RefData
    {
        std::shared_ptr<ContainerStore> mStore;
        Locals mLocals;
        const void* getCustomData() const { return mStore.get(); }
        Locals& getLocals() { return mLocals; }
        void setLuaScripts(std::nullptr_t) {}
        void setBaseNode(std::nullptr_t) {}
    };

    template <class T>
    struct LiveCellRef;
    struct LiveCellRefBase
    {
        const Class* mClass;
        CellRef mRef;
        RefData mData;
        LiveCellRefBase(unsigned int type, const ESM::RefId& id);
        virtual ~LiveCellRefBase() = default;
        unsigned int getType() const;
        std::string_view getTypeDescription() const { return "thing"; }
        bool isDeleted() const { return false; }
        template <class T>
        static const LiveCellRef<T>* dynamicCast(const LiveCellRefBase* value)
        {
            if (auto* ref = dynamic_cast<const LiveCellRef<T>*>(value))
                return ref;
            throw std::runtime_error("something of another kind");
        }
        template <class T>
        static LiveCellRef<T>* dynamicCast(LiveCellRefBase* value)
        {
            if (auto* ref = dynamic_cast<LiveCellRef<T>*>(value))
                return ref;
            throw std::runtime_error("something of another kind");
        }
    };
    template <class T>
    struct LiveCellRef : LiveCellRefBase
    {
        const T* mBase;
        LiveCellRef(const ESM::CellRef& ref, const T* base)
            : LiveCellRefBase(T::sRecordId, base ? base->mId : ref.mRefID)
            , mBase(base)
        {
        }
        static bool checkState(const ESM::ObjectState&) { return true; }
        void load(const ESM::ObjectState&) {}
        void save(ESM::ObjectState&) const {}
    };

    template <class T>
    struct CellRefList
    {
        using List = std::list<LiveCellRef<T>>;
        List mList;
    };
}

#include "mwworld/ptr.hpp"

#include "mwworld/containerstore.hpp"

namespace MWMechanics
{
    struct CreatureStats
    {
        int getLevel() const; // the player's: itemref.cpp
    };
}

namespace MWWorld
{
    // Nobody puts anything on here.
    class InventoryStore : public ContainerStore
    {
    public:
        enum
        {
            Slot_Helmet,
            Slot_Cuirass,
            Slot_Greaves,
            Slot_LeftPauldron,
            Slot_RightPauldron,
            Slot_LeftGauntlet,
            Slot_RightGauntlet,
            Slot_Boots,
            Slot_CarriedRight,
            Slot_CarriedLeft,
            Slots
        };
        bool isEquipped(const ConstPtr&) const { return false; }
        ContainerStoreIterator getSlot(int) { return end(); }
        ConstContainerStoreIterator getSlot(int) const { return end(); }
    };

    struct Action
    {
        void execute(const Ptr&, bool) {}
    };

    // What the functions ask of a thing by its kind (apps/openmw/mwclass/).
    class Class
    {
        unsigned int mType;

    public:
        explicit Class(unsigned int type)
            : mType(type)
        {
        }
        static const Class& get(unsigned int type);
        unsigned int getType() const { return mType; }
        bool isActor() const { return mType == ESM::REC_NPC_ || mType == ESM::REC_CREA; }
        bool isNpc() const { return mType == ESM::REC_NPC_; }
        std::string_view getName(const ConstPtr& ptr) const; // getNameOrId
        ESM::RefId getScript(const ConstPtr& ptr) const;
        ESM::RefId getEnchantment(const ConstPtr&) const { return {}; }
        bool hasItemHealth(const ConstPtr&) const { return false; }
        int getItemHealth(const ConstPtr&) const { return 1; }
        int getItemMaxHealth(const ConstPtr&) const { return 1; }
        float getRemainingUsageTime(const ConstPtr&) const { return -1.f; }
        bool isGold(const ConstPtr& ptr) const // Miscellaneous::isGold
        {
            const ESM::RefId& id = ptr.getCellRef().getRefId();
            return mType == ESM::REC_MISC
                && (id == "gold_001" || id == "gold_005" || id == "gold_010" || id == "gold_025" || id == "gold_100");
        }
        bool isSoulGem(const ConstPtr&) const { return false; }
        bool showsInInventory(const ConstPtr&) const { return true; }
        ESM::RefId getEquipmentSkill(const ConstPtr&) const { return {}; }
        std::unique_ptr<Action> use(const ConstPtr&, bool) const { return std::make_unique<Action>(); }
        ContainerStore& getContainerStore(const Ptr& ptr) const;
        InventoryStore& getInventoryStore(const Ptr& ptr) const;
        MWMechanics::CreatureStats getCreatureStats(const Ptr&) const { return {}; }
        void modifyBaseInventory(const ESM::RefId& holder, const ESM::RefId& item, int amount) const;
    };
    inline LiveCellRefBase::LiveCellRefBase(unsigned int type, const ESM::RefId& id)
        : mClass(&Class::get(type))
        , mRef(id)
    {
    }
    inline unsigned int LiveCellRefBase::getType() const
    {
        return mClass->getType();
    }

    template <class T>
    class Store
    {
        std::map<ESM::RefId, const T*> mAll;
        std::deque<T> mKept; // records stay where they are, as OpenMW's

    public:
        const T* search(const ESM::RefId& id) const
        {
            auto it = mAll.find(id);
            return it == mAll.end() ? nullptr : it->second;
        }
        const T* find(const ESM::RefId& id) const
        {
            if (const T* found = search(id))
                return found;
            throw std::runtime_error("no record " + id.getRefIdString());
        }
        const T* insert(const T& record)
        {
            return mAll[record.mId] = &mKept.emplace_back(record);
        }
        const std::map<ESM::RefId, const T*>& all() const { return mAll; }
    };
    class ESMStore
    {
    public:
        std::map<ESM::RefId, int> mIds, mCounts; // each one's type; how many are placed
        template <class T>
        Store<T>& mine() const
        {
            static Store<T> store;
            return store;
        }
        template <class T>
        const Store<T>& get() const
        {
            return mine<T>();
        }
        template <class T>
        const T* overrideRecord(const T& record)
        {
            mIds[record.mId] = T::sRecordId;
            return mine<T>().insert(record);
        }
        int find(const ESM::RefId& id) const
        {
            auto it = mIds.find(id);
            return it == mIds.end() ? 0 : it->second;
        }
        int getRefCount(const ESM::RefId& id) const
        {
            auto it = mCounts.find(id);
            return it == mCounts.end() ? 0 : it->second;
        }
    };

    class ManualRef
    {
        std::shared_ptr<LiveCellRefBase> mRef;
        Ptr mPtr;
        template <class T>
        bool made(const ESMStore& store, const ESM::RefId& id, int type)
        {
            if (type != T::sRecordId)
                return false;
            mRef = std::make_shared<LiveCellRef<T>>(ESM::CellRef{ id }, store.get<T>().find(id));
            return true;
        }

    public:
        ManualRef(const ESMStore& store, const ESM::RefId& id, int count = 1)
        {
            const int type = store.find(id);
            const bool found = made<ESM::Potion>(store, id, type) || made<ESM::Apparatus>(store, id, type)
                || made<ESM::Armor>(store, id, type) || made<ESM::Book>(store, id, type)
                || made<ESM::Clothing>(store, id, type) || made<ESM::Ingredient>(store, id, type)
                || made<ESM::Light>(store, id, type) || made<ESM::Lockpick>(store, id, type)
                || made<ESM::Miscellaneous>(store, id, type) || made<ESM::Probe>(store, id, type)
                || made<ESM::Repair>(store, id, type) || made<ESM::Weapon>(store, id, type)
                || made<ESM::ItemLevList>(store, id, type) || made<ESM::CreatureLevList>(store, id, type)
                || made<ESM::Container>(store, id, type) || made<ESM::Creature>(store, id, type)
                || made<ESM::NPC>(store, id, type) || made<ESM::Activator>(store, id, type);
            if (!found)
                throw std::logic_error("failed to create manual cell ref for " + id.getRefIdString());
            mPtr = Ptr(mRef.get());
            mPtr.getCellRef().setCount(count);
        }
        const Ptr& getPtr() const { return mPtr; }
    };

    struct LocalScripts
    {
        void add(const ESM::RefId&, const Ptr&) {}
    };
    struct WorldModel
    {
        void registerPtr(const Ptr&) {}
    };
}

namespace MWMechanics
{
    MWWorld::Ptr getPlayer();
    inline bool rechargeItem(const MWWorld::Ptr&, float, float)
    {
        return false;
    }
    inline int getEnchantmentCharge(const ESM::Enchantment&)
    {
        return 0;
    }
}

namespace MWGui
{
    enum ShowInDialogueMode
    {
        ShowInDialogueMode_IfPossible,
        ShowInDialogueMode_Only,
        ShowInDialogueMode_Never
    };
}

namespace MyGUI
{
    struct UString
    {
    };
    // Fills "#{name}" in with the game setting: itemref.cpp's texts.
    struct LanguageManager
    {
        static LanguageManager& getInstance()
        {
            static LanguageManager manager;
            return manager;
        }
        std::string replaceTags(std::string_view line) const;
    };
}

namespace MWBase
{
    class World
    {
    public:
        Misc::Rng::Generator mDice;
        MWWorld::LocalScripts mScripts;
        MWWorld::Ptr getPlayerPtr() const { return MWMechanics::getPlayer(); }
        Misc::Rng::Generator& getPrng() { return mDice; }
        MWWorld::LocalScripts& getLocalScripts() { return mScripts; }
        std::vector<MWWorld::Ptr> getAll(const ESM::RefId& id) const;
        MWWorld::Ptr getPtr(const ESM::RefId& id, bool required) const;
    };
    struct WindowManager
    {
        void messageBox(const std::string& message, MWGui::ShowInDialogueMode mode);
        void inventoryUpdated(const MWWorld::Ptr&) {}
        void useItem(const MWWorld::Ptr&, bool) {}
    };
    struct Environment
    {
        static Environment& get()
        {
            static Environment environment;
            return environment;
        }
        World mWorld;
        WindowManager mWindows;
        MWWorld::ESMStore mStore;
        MWWorld::WorldModel mModel;
        World* getWorld() { return &mWorld; }
        WindowManager* getWindowManager() { return &mWindows; }
        MWWorld::ESMStore* getESMStore() { return &mStore; }
        MWWorld::WorldModel* getWorldModel() { return &mModel; }
    };
}

namespace Interpreter
{
    class Interpreter;
    class Runtime;
}

namespace MWScript
{
    // Whom a function is about: the run's own, or someone by their ID.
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
}

#endif

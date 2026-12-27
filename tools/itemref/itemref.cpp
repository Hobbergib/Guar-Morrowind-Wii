// What people have: OpenMW's container store, levelled lists and item
// functions (mwworld/containerstore.cpp, mwmechanics/levelledlist.cpp and
// inventory.hpp, mwscript/containerextensions.cpp) on one side, with its
// interpreter; on the other Guar's (source/world/itemstore.c, source/game/
// itemfile.c, source/script/scriptitems.c, source/script/scriptvm.c) on the
// file the converter made of the same game (makeworld.py).
//
// Little scripts give things to people, creatures, containers and the
// player, take them away and count them, by name or not, with items, lists
// and names there's nothing of; after each both must have counted, said and
// complained about the same, and every so often everyone must have the same
// things in the same order. The dice fall the same way for both.
//
//   itemref DIR [--steps N] [--seed S] [--damage N]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <random>
#include <sstream>

#include <components/compiler/exception.hpp>
#include <components/compiler/extensions.hpp>
#include <components/compiler/extensions0.hpp>
#include <components/compiler/fileparser.hpp>
#include <components/compiler/scanner.hpp>
#include <components/compiler/streamerrorhandler.hpp>
#include <components/interpreter/installopcodes.hpp>
#include <components/interpreter/interpreter.hpp>
#include <components/interpreter/runtime.hpp>

#include "mwmechanics/inventory.hpp"
#include "mwscript/containerextensions.hpp"

extern "C" {
#include "core/log.h"
#include "core/pack.h"
#include "game/itemfile.h"
#include "script/scriptitems.h"
#include "script/scriptops.h"
#include "script/scriptvm.h"
#include "world/itemstore.h"
}

namespace
{
    std::mt19937 rng;
    int roll(int low, int high) { return std::uniform_int_distribution<int>(low, high)(rng); }
    bool chance(int percent) { return roll(1, 100) <= percent; }

    // The game's settings a message is made of, some with odd ways to write them.
    const std::map<std::string, std::string> k_settings
        = { { "sNotifyMessage60", "%s has been added to your inventory." },
              { "sNotifyMessage61", "%d of %s: yours, all 100%% of them" },
              { "sNotifyMessage62", "gone: %s" }, { "sNotifyMessage63", "%d %s has been removed from your inventory." } };

    int s_level = 1;

    // ---- the game, as OpenMW's side has it ---------------------------------

    struct Placed
    {
        std::shared_ptr<MWWorld::LiveCellRefBase> ref;
        ItemOwner owner; // Guar's
        WorldRef where;
        std::string id;
    };
    std::vector<Placed> placed; // in the load order's order; the player's is the first
    MWWorld::CellStore s_cell;
    std::vector<ESM::RefId> s_items, s_lists, s_holders;
    MWWorld::Ptr s_now; // whom the run is on

    MWWorld::ESMStore& store() { return MWBase::Environment::get().mStore; }
    MWWorld::Ptr ptrOf(const Placed& p) { return MWWorld::Ptr(p.ref.get(), &s_cell); }
    const Placed* placedAs(const MWWorld::LiveCellRefBase* ref)
    {
        for (const Placed& p : placed)
            if (p.ref.get() == ref)
                return &p;
        return nullptr;
    }

    struct Sub
    {
        uint32_t tag;
        const uint8_t* data;
        uint32_t size;
        std::string text() const
        {
            const char* p = reinterpret_cast<const char*>(data);
            return std::string(p, strnlen(p, size));
        }
        template <class T>
        T at(size_t offset) const
        {
            T v{};
            if (offset + sizeof v <= size)
                std::memcpy(&v, data + offset, sizeof v);
            return v;
        }
    };

    uint32_t u32(const uint8_t* p)
    {
        uint32_t v;
        std::memcpy(&v, p, 4);
        return v;
    }

    // Where a kind of item has its weight; its value comes after it.
    template <class T>
    void loadItem(const std::vector<Sub>& subs, const char (&tag)[5], size_t weightAt, bool shortValue = false)
    {
        T record;
        for (const Sub& s : subs)
        {
            if (s.tag == ESM::fourCC("NAME"))
                record.mId = ESM::RefId::stringRefId(s.text());
            else if (s.tag == ESM::fourCC("FNAM"))
                record.mName = s.text();
            else if (s.tag == ESM::fourCC("SCRI"))
                record.mScript = ESM::RefId::stringRefId(s.text());
            else if (s.tag == ESM::fourCC(tag))
            {
                record.mData.mWeight = s.at<float>(weightAt);
                record.mData.mValue = shortValue ? s.at<uint16_t>(weightAt + 4) : s.at<int32_t>(weightAt + 4);
            }
        }
        store().overrideRecord(record);
        s_items.push_back(record.mId);
    }

    template <class T>
    void loadHolder(const std::vector<Sub>& subs)
    {
        T record;
        for (const Sub& s : subs)
        {
            if (s.tag == ESM::fourCC("NAME"))
                record.mId = ESM::RefId::stringRefId(s.text());
            else if (s.tag == ESM::fourCC("NPCO")) // InventoryList::add
                record.mInventory.mList.push_back({ s.at<int32_t>(0),
                    ESM::RefId::stringRefId(Sub{ 0, s.data + 4, s.size - 4 }.text()) });
        }
        store().overrideRecord(record);
        s_holders.push_back(record.mId);
    }

    void loadList(const std::vector<Sub>& subs) // LevelledListBase::load
    {
        ESM::ItemLevList list;
        for (const Sub& s : subs)
        {
            if (s.tag == ESM::fourCC("NAME"))
                list.mId = ESM::RefId::stringRefId(s.text());
            else if (s.tag == ESM::fourCC("DATA"))
                list.mFlags = s.at<int32_t>(0);
            else if (s.tag == ESM::fourCC("NNAM"))
                list.mChanceNone = s.at<uint8_t>(0);
            else if (s.tag == ESM::fourCC("INAM"))
                list.mList.push_back({ ESM::RefId::stringRefId(s.text()), 0 });
            else if (s.tag == ESM::fourCC("INTV"))
                list.mList.back().mLevel = s.at<uint16_t>(0);
        }
        store().overrideRecord(list);
        s_lists.push_back(list.mId);
    }

    std::vector<uint8_t> readFile(const std::string& path)
    {
        std::ifstream in(path, std::ios::binary);
        return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
    }

    void loadRecords(const std::string& path)
    {
        const std::vector<uint8_t> all = readFile(path);
        for (size_t at = 0; at + 16 <= all.size();)
        {
            const uint32_t type = u32(&all[at]), size = u32(&all[at + 4]);
            std::vector<Sub> subs;
            for (size_t p = at + 16; p + 8 <= at + 16 + size; p += 8 + u32(&all[p + 4]))
                subs.push_back({ u32(&all[p]), &all[p] + 8, u32(&all[p + 4]) });
            at += 16 + size;
            using namespace ESM;
            switch (type)
            {
                case REC_ALCH: loadItem<Potion>(subs, "ALDT", 0); break;
                case REC_APPA: loadItem<Apparatus>(subs, "AADT", 8); break;
                case REC_ARMO: loadItem<Armor>(subs, "AODT", 4); break;
                case REC_BOOK: loadItem<Book>(subs, "BKDT", 0); break;
                case REC_CLOT: loadItem<Clothing>(subs, "CTDT", 4, true); break;
                case REC_INGR: loadItem<Ingredient>(subs, "IRDT", 0); break;
                case REC_LIGH: loadItem<Light>(subs, "LHDT", 0); break;
                case REC_LOCK: loadItem<Lockpick>(subs, "LKDT", 0); break;
                case REC_MISC: loadItem<Miscellaneous>(subs, "MCDT", 0); break;
                case REC_PROB: loadItem<Probe>(subs, "PBDT", 0); break;
                case REC_REPA: loadItem<Repair>(subs, "RIDT", 0); break;
                case REC_WEAP: loadItem<Weapon>(subs, "WPDT", 0); break;
                case REC_LEVI: loadList(subs); break;
                case REC_CONT: loadHolder<Container>(subs); break;
                case REC_CREA: loadHolder<Creature>(subs); break;
                case REC_NPC_: loadHolder<NPC>(subs); break;
                case REC_ACTI: loadHolder<Activator>(subs); break;
                default: break;
            }
        }
    }

    template <class T>
    std::shared_ptr<MWWorld::LiveCellRefBase> place(const ESM::RefId& id)
    {
        return std::make_shared<MWWorld::LiveCellRef<T>>(ESM::CellRef{ id }, store().get<T>().find(id));
    }

    void addPlaced(const std::string& name, WorldRef where, bool player)
    {
        const ESM::RefId id = ESM::RefId::stringRefId(name);
        const int type = store().find(id);
        Placed p{ type == ESM::REC_NPC_  ? place<ESM::NPC>(id)
                : type == ESM::REC_CREA ? place<ESM::Creature>(id)
                : type == ESM::REC_CONT ? place<ESM::Container>(id)
                : type == ESM::REC_ACTI ? place<ESM::Activator>(id)
                                        : nullptr,
            {}, where, name };
        if (!player)
            store().mCounts[id]++;
        if (!p.ref)
            return; // a door, a tree
        itemstore_owner(pack_hash(name.c_str()), player, where, &p.owner);
        placed.push_back(std::move(p));
    }

    // ---- what was said and complained about --------------------------------

    struct Heard
    {
        std::vector<std::string> said, reported;
        bool failed = false;
        int32_t count = 0;
        std::string text() const
        {
            std::ostringstream out;
            out << count << (failed ? " stopped" : "");
            for (const std::string& s : said)
                out << " [" << s << "]";
            for (const std::string& s : reported)
                out << " <" << s << ">";
            return out.str();
        }
    } theirs, ours;

    // A run's context: one local, "got", and nothing else.
    class Context : public Interpreter::Context
    {
    public:
        ESM::RefId getTarget() const override { return {}; }
        int getLocalShort(int) const override { return 0; }
        int getLocalLong(int) const override { return theirs.count; }
        float getLocalFloat(int) const override { return 0.f; }
        void setLocalShort(int, int) override {}
        void setLocalLong(int, int value) override { theirs.count = value; }
        void setLocalFloat(int, float) override {}
        using Interpreter::Context::messageBox;
        void messageBox(std::string_view, const std::vector<std::string>&) override {}
        void report(const std::string& message) override { theirs.reported.push_back(message); }
        int getGlobalShort(std::string_view) const override { return 0; }
        int getGlobalLong(std::string_view) const override { return 0; }
        float getGlobalFloat(std::string_view) const override { return 0.f; }
        void setGlobalShort(std::string_view, int) override {}
        void setGlobalLong(std::string_view, int) override {}
        void setGlobalFloat(std::string_view, float) override {}
        std::vector<std::string> getGlobals() const override { return {}; }
        char getGlobalType(std::string_view) const override { return ' '; }
        std::string getActionBinding(std::string_view) const override { return {}; }
        std::string_view getActorName() const override { return {}; }
        std::string_view getNPCRace() const override { return {}; }
        std::string_view getNPCClass() const override { return {}; }
        std::string_view getNPCFaction() const override { return {}; }
        std::string_view getNPCRank() const override { return {}; }
        std::string_view getPCName() const override { return {}; }
        std::string_view getPCRace() const override { return {}; }
        std::string_view getPCClass() const override { return {}; }
        std::string_view getPCRank() const override { return {}; }
        std::string_view getPCNextRank() const override { return {}; }
        int getPCBounty() const override { return 0; }
        std::string_view getCurrentCellName() const override { return {}; }
        int getMemberShort(ESM::RefId, std::string_view, bool) const override { return 0; }
        int getMemberLong(ESM::RefId, std::string_view, bool) const override { return 0; }
        float getMemberFloat(ESM::RefId, std::string_view, bool) const override { return 0.f; }
        void setMemberShort(ESM::RefId, std::string_view, int, bool) override {}
        void setMemberLong(ESM::RefId, std::string_view, int, bool) override {}
        void setMemberFloat(ESM::RefId, std::string_view, float, bool) override {}
    };
}

// ---- the stand-ins' other halves --------------------------------------------

const MWWorld::Class& MWWorld::Class::get(unsigned int type)
{
    static std::map<unsigned int, Class> all;
    return all.try_emplace(type, type).first->second;
}

namespace
{
    // The record of an item or a holder, for what all of them have.
    template <class F>
    void withRecord(const MWWorld::ConstPtr& ptr, F&& f)
    {
        using namespace ESM;
        const auto as = [&]<class T>(const T*) {
            if (ptr.getType() == T::sRecordId)
                f(*ptr.get<T>()->mBase);
        };
        const auto each = [&]<class... T>(const T*... none) { (as(none), ...); };
        each((const Potion*)0, (const Apparatus*)0, (const Armor*)0, (const Book*)0, (const Clothing*)0,
            (const Ingredient*)0, (const Light*)0, (const Lockpick*)0, (const Miscellaneous*)0, (const Probe*)0,
            (const Repair*)0, (const Weapon*)0, (const ItemLevList*)0, (const Container*)0, (const Creature*)0,
            (const NPC*)0);
    }
}

std::string_view MWWorld::Class::getName(const ConstPtr& ptr) const
{
    std::string_view name;
    if (mType != ESM::REC_LEVI) // ItemLevList::getName: none
        withRecord(ptr, [&](const auto& r) { name = r.mName.empty() ? r.mId.getRefIdString() : r.mName; });
    return name;
}
ESM::RefId MWWorld::Class::getScript(const ConstPtr& ptr) const
{
    ESM::RefId script;
    withRecord(ptr, [&](const auto& r) { script = r.mScript; });
    return script;
}

namespace
{
    // Npc::ensureCustomData, Creature's and Container's, as far as their
    // things go: made here when they're asked for, not as the cell loads,
    // with the dice Guar has for this one.
    template <class T>
    MWWorld::ContainerStore* storeOf(const MWWorld::Ptr& ptr)
    {
        MWWorld::LiveCellRef<T>* ref = ptr.get<T>();
        if (ref->mData.mStore)
            return ref->mData.mStore.get();
        ref->mBase = store().get<T>().find(ref->mRef.getRefId());
        ref->mData.mStore = std::make_shared<MWWorld::InventoryStore>();
        ref->mData.mStore->setPtr(ptr);
        const Placed* p = placedAs(ref);
        Dice dice;
        itemstore_dice(&p->owner, &dice);
        if (T::sRecordId == ESM::REC_CONT)
            ref->mData.mStore->fillNonRandom(ref->mBase->mInventory, ESM::RefId(), dice.state);
        else
        {
            Misc::Rng::Generator prng(dice.state);
            ref->mData.mStore->fill(ref->mBase->mInventory, ref->mRef.getRefId(), prng);
        }
        return ref->mData.mStore.get();
    }
}

MWWorld::ContainerStore& MWWorld::Class::getContainerStore(const Ptr& ptr) const
{
    if (mType == ESM::REC_NPC_)
        return *storeOf<ESM::NPC>(ptr);
    if (mType == ESM::REC_CREA)
        return *storeOf<ESM::Creature>(ptr);
    if (mType == ESM::REC_CONT)
        return *storeOf<ESM::Container>(ptr);
    throw std::runtime_error("class does not have a container store");
}
MWWorld::InventoryStore& MWWorld::Class::getInventoryStore(const Ptr& ptr) const
{
    return static_cast<InventoryStore&>(getContainerStore(ptr));
}
void MWWorld::Class::modifyBaseInventory(const ESM::RefId& holder, const ESM::RefId& item, int amount) const
{
    if (mType == ESM::REC_NPC_)
        MWMechanics::modifyBaseInventory<ESM::NPC>(holder, item, amount);
    else if (mType == ESM::REC_CREA)
        MWMechanics::modifyBaseInventory<ESM::Creature>(holder, item, amount);
    else
        MWMechanics::modifyBaseInventory<ESM::Container>(holder, item, amount);
}

MWWorld::SafePtr::SafePtr(const Ptr& ptr)
    : mPtr(ptr)
{
}
void MWWorld::SafePtr::update() const {}

int MWMechanics::CreatureStats::getLevel() const
{
    return s_level;
}
MWWorld::Ptr MWMechanics::getPlayer()
{
    return ptrOf(placed[0]);
}
std::string MyGUI::LanguageManager::replaceTags(std::string_view line) const
{
    return k_settings.at(std::string(line.substr(2, line.size() - 3)));
}
void MWBase::WindowManager::messageBox(const std::string& message, MWGui::ShowInDialogueMode mode)
{
    theirs.said.push_back(mode == MWGui::ShowInDialogueMode_Only ? message : "(anywhere) " + message);
}
std::vector<MWWorld::Ptr> MWBase::World::getAll(const ESM::RefId& id) const
{
    std::vector<MWWorld::Ptr> all;
    for (const Placed& p : placed)
        if (ESM::RefId::stringRefId(p.id) == id)
            all.push_back(ptrOf(p));
    return all;
}
MWWorld::Ptr MWScript::ImplicitRef::operator()(Interpreter::Runtime&, bool required, bool) const
{
    if (required && s_now.isEmpty())
        throw std::runtime_error("no implicit reference");
    return s_now;
}
MWWorld::Ptr MWScript::ExplicitRef::operator()(Interpreter::Runtime& runtime, bool required, bool) const
{
    const ESM::RefId id = ESM::RefId::stringRefId(runtime.getStringLiteral(runtime[0].mInteger));
    runtime.pop();
    const std::vector<MWWorld::Ptr> all = MWBase::Environment::get().getWorld()->getAll(id);
    if (required && all.empty())
        throw std::runtime_error("Failed to find an instance of object");
    return all.empty() ? MWWorld::Ptr() : all[0];
}

// ---- what scriptitems.c reaches for --------------------------------------------

namespace
{
    const Placed* s_on; // whom the run is on, or none

    void target(const Placed& p, ScriptTarget* out)
    {
        *out = ScriptTarget{};
        out->has_ref = true;
        out->is_player = &p == &placed[0];
        out->actor = MWWorld::Class::get(p.ref->getType()).isActor();
        out->ref = p.where;
        std::snprintf(out->object, sizeof out->object, "%s", p.id.c_str());
    }
}

extern "C" {
bool scriptops_implicit(ScriptRuntime* rt, ScriptTarget* out, bool required)
{
    *out = ScriptTarget{};
    if (s_on)
        target(*s_on, out);
    else if (required)
        scriptvm_fail(rt, "no implicit reference");
    return s_on != nullptr;
}
bool scriptops_explicit(ScriptRuntime* rt, ScriptTarget* out, bool required)
{
    const std::string id = scriptops_pop_string(rt);
    *out = ScriptTarget{};
    for (const Placed& p : placed)
        if (ESM::RefId::stringRefId(p.id) == ESM::RefId::stringRefId(id))
        {
            target(p, out);
            return true;
        }
    if (required)
        scriptvm_fail(rt, "nobody of that name");
    return false;
}
const char* scriptops_pop_string(ScriptRuntime* rt)
{
    if (!scriptvm_need(rt, 1))
        return "";
    const char* s = scriptvm_string_literal(rt, scriptvm_at(rt, 0)->i);
    scriptvm_pop(rt);
    return rt->failed ? "" : s;
}
void scriptops_report(ScriptRuntime*, const char* message)
{
    ours.reported.push_back(message);
}
bool talking_message(const char* text)
{
    ours.said.push_back(text);
    return true;
}
const char* gmst_string(const char* name, const char*)
{
    return k_settings.at(name).c_str();
}
void log_message(LogLevel, const char*, const char* format, ...)
{
    std::printf("  log: %s\n", format);
}
}

namespace
{
    // ---- running a script both ways -----------------------------------------

    class CompilerContext : public Compiler::Context
    {
    public:
        bool canDeclareLocals() const override { return true; }
        char getGlobalType(const std::string&) const override { return ' '; }
        std::pair<char, bool> getMemberType(const std::string&, const ESM::RefId&) const override { return { ' ', false }; }
        bool isId(const ESM::RefId&) const override { return true; }
    };

    void run(const std::string& line)
    {
        static Compiler::Extensions extensions;
        static Interpreter::Interpreter interpreter;
        static bool ready = false;
        if (!ready)
        {
            Compiler::registerExtensions(extensions);
            Interpreter::installOpcodes(interpreter);
            MWScript::Container::installOpcodes(interpreter);
            scriptitems_init();
            ready = true;
        }
        CompilerContext compiler;
        compiler.setExtensions(&extensions);
        Compiler::StreamErrorHandler errors;
        Compiler::FileParser parser(errors, compiler);
        std::istringstream input("begin step\nlong got\n" + line + "\nend\n");
        Compiler::Scanner scanner(errors, input, &extensions);
        scanner.scan(parser);
        const Interpreter::Program program = parser.getProgram();
        if (!errors.isGood() || program.mInstructions.empty())
        {
            std::printf("doesn't compile: %s\n", line.c_str());
            std::exit(1);
        }

        theirs = ours = Heard{};
        s_now = s_on ? ptrOf(*s_on) : MWWorld::Ptr();
        Context context;
        try
        {
            interpreter.run(program, context);
        }
        catch (const std::exception&)
        {
            theirs.failed = true;
        }

        std::vector<const char*> strings;
        for (const std::string& s : program.mStrings)
            strings.push_back(s.c_str());
        const ScriptProgram c = { program.mInstructions.data(), static_cast<uint32_t>(program.mInstructions.size()),
            program.mIntegers.data(), static_cast<uint32_t>(program.mIntegers.size()), program.mFloats.data(),
            static_cast<uint32_t>(program.mFloats.size()), strings.data(), static_cast<uint32_t>(strings.size()) };
        ScriptContext mine{};
        mine.get_local_long = [](void*, int) { return static_cast<int>(ours.count); };
        mine.set_local_long = [](void*, int, int v) { ours.count = v; };
        char error[128];
        ours.failed = !scriptvm_run(&c, &mine, error, sizeof error);
    }

    // ---- comparing what everyone has --------------------------------------------

    std::string describe(const std::string& id, int count)
    {
        std::string lower = id;
        for (char& c : lower)
            c = Misc::StringUtils::toLower(c);
        return lower + "*" + std::to_string(count) + " ";
    }

    struct Mine
    {
        std::string kinds[ITEM_KINDS]; // OpenMW's lists go by kind
        double weight = 0;
    };

    long s_stacks = 0, s_different = 0;

    bool same(const std::string& a, const std::string& b, const std::string& what)
    {
        if (a == b)
            return true;
        if (s_different++ < 12)
            std::printf("  %s\n    OpenMW: %.300s\n    Guar:   %.300s\n", what.c_str(), a.c_str(), b.c_str());
        return false;
    }

    void compareStores()
    {
        const ItemFile* file = itemstore_file();
        for (const Placed& p : placed)
        {
            if (p.ref->getType() == ESM::REC_ACTI)
                continue;
            const bool made = !p.ref->mData.mStore;
            MWWorld::ContainerStore& has = p.ref->mClass->getContainerStore(ptrOf(p));
            std::string all;
            for (const auto&& item : has)
            {
                all += describe(item.getCellRef().getRefId().getRefIdString(), item.getCellRef().getCount(false));
                s_stacks++;
            }
            Mine mine;
            itemstore_each(
                &p.owner,
                [](void* to, int item, int count) {
                    const ItemRecord& r = itemstore_file()->items[item];
                    Mine* m = static_cast<Mine*>(to);
                    m->kinds[r.kind] += describe(itemstore_file()->text + r.spelled, count);
                    m->weight += static_cast<double>(r.weight) * std::abs(count);
                    return true;
                },
                &mine);
            std::string text;
            for (const std::string& kind : mine.kinds)
                text += kind;
            same(all, text, "what " + p.id + " has");
            const double weight = has.getWeight();
            if (std::abs(weight - mine.weight) > 0.001 * (1 + weight))
                same(std::to_string(weight), std::to_string(mine.weight), "what " + p.id + "'s things weigh");
            // By chance it's asked for one of them, and something else.
            for (int i = 0; i < 2 && file->item_count; i++)
            {
                const int item = roll(0, file->item_count - 1);
                const char* id = file->text + file->items[item].spelled;
                same(std::to_string(has.count(ESM::RefId::stringRefId(id))), std::to_string(itemstore_count(&p.owner, item)),
                    std::string("how many of ") + id + " " + p.id + " has");
            }
            if (made)
                p.ref->mData.mStore.reset(); // nobody asked yet
        }
    }

    // The items' own numbers, as OpenMW's loaders have them.
    template <class T>
    void compareItems(long& items)
    {
        const ItemFile* file = itemstore_file();
        for (const auto& [id, record] : store().get<T>().all())
        {
            const int item = itemfile_find(file, id.getRefIdString().c_str());
            items++;
            if (item == ITEM_NONE || itemfile_is_list(file, item))
            {
                same(id.getRefIdString(), "not there", "an item");
                continue;
            }
            const ItemRecord& r = file->items[item];
            const std::string name = record->mName.empty() ? record->mId.getRefIdString() : record->mName;
            same(name, file->text + r.name, "the name of " + id.getRefIdString());
            same(std::to_string(record->mData.mWeight), std::to_string(r.weight), "the weight of " + id.getRefIdString());
            same(std::to_string(record->mData.mValue), std::to_string(r.value), "the value of " + id.getRefIdString());
            same(record->mScript.empty() ? "no script" : "a script", r.script ? "a script" : "no script",
                id.getRefIdString());
        }
    }

    void startWorld(uint32_t seed)
    {
        itemstore_new_world(seed);
        // The dice scripts' lists fall by: the state is in the save.
        std::vector<uint8_t> blob(itemstore_write(nullptr, 0));
        itemstore_write(blob.data(), blob.size());
        const uint32_t state = uint32_t(blob[12]) << 24 | blob[13] << 16 | blob[14] << 8 | blob[15];
        MWBase::Environment::get().getWorld()->getPrng().seed(state);
    }

    std::string randomId(const std::vector<ESM::RefId>& from)
    {
        std::string id = from[roll(0, static_cast<int>(from.size()) - 1)].getRefIdString();
        if (chance(20))
            for (char& c : id)
                c = Misc::StringUtils::toLower(c);
        return id;
    }

    // Something they have, by its ID, or "".
    std::string oneOfTheirs(const ItemOwner& owner)
    {
        std::vector<int> items;
        itemstore_each(
            &owner,
            [](void* to, int item, int) {
                static_cast<std::vector<int>*>(to)->push_back(item);
                return true;
            },
            &items);
        const ItemFile* file = itemstore_file();
        return items.empty() ? "" : file->text + file->items[items[roll(0, static_cast<int>(items.size()) - 1)]].spelled;
    }

    void compare(int steps)
    {
        long counted = 0, changed = 0, saved = 0;
        for (int step = 0; step < steps; step++)
        {
            const Placed& p = placed[chance(35) ? 0 : roll(0, static_cast<int>(placed.size()) - 1)];
            const bool byName = &p == &placed[0] || chance(50);
            s_on = byName && chance(70) ? nullptr : &p; // by name it doesn't matter who runs it
            std::string item = p.owner.holder >= 0 && chance(45) ? oneOfTheirs(p.owner) : "";
            if (item.empty())
                item = chance(12) ? randomId(s_lists) : chance(4) ? "nothing there is" : randomId(s_items);
            // What has a script is a stack each: 65,533 of it (-3) would take OpenMW a minute.
            const int what_ = itemfile_find(itemstore_file(), item.c_str());
            const bool each = what_ != ITEM_NONE
                && (itemfile_is_list(itemstore_file(), what_) || itemstore_file()->items[what_].script);
            const int count = chance(60) || each ? roll(0, 5) : chance(50) ? roll(6, 400) : roll(-3, 0);
            const int what = roll(0, 2);
            const std::string who = byName ? "\"" + p.id + "\"->" : "";
            if (s_level < 30 && chance(1))
                itemstore_set_level(++s_level);
            const std::string line = what == 0 ? who + "AddItem \"" + item + "\" " + std::to_string(count)
                : what == 1                    ? who + "RemoveItem \"" + item + "\" " + std::to_string(count)
                                               : "set got to ( " + who + "GetItemCount \"" + item + "\" )";
            run(line);
            counted += what == 2;
            changed += what != 2;
            same(theirs.text(), ours.text(), line + (byName ? "" : " on " + p.id));
            // OpenMW keeps what people have from when their cell loads; here
            // it's once it's something else than their record says. And a
            // container is filled by its record again as it's opened
            // (ContainerStore::resolve), whatever was in it till then.
            for (const Placed& other : placed)
                if (!itemstore_has_own(&other.owner))
                    other.ref->mData.mStore.reset();
            if (step % 100 == 99)
                compareStores();
            if (step % 500 == 499) // everything saved, forgotten and loaded
            {
                std::vector<uint8_t> blob(itemstore_write(nullptr, 0) + 40);
                const size_t size = itemstore_write(blob.data(), blob.size());
                itemstore_new_world(static_cast<uint32_t>(step));
                same(std::to_string(size), std::to_string(itemstore_read(blob.data(), blob.size())), "a save's size");
                compareStores();
                saved++;
            }
            if (s_different >= 12)
                break;
        }
        std::printf("itemref: %d steps: %ld changes and %ld counts; %ld stacks compared, saved and loaded %ld times; %ld differ\n",
            steps, changed, counted, s_stacks, saved, s_different);
    }

    // ---- damaged files -------------------------------------------------------------

    void damage(const std::vector<uint8_t>& good, int files)
    {
        long opened = 0, things = 0;
        for (int i = 0; i < files; i++)
        {
            std::vector<uint64_t> room(good.size() / 8 + 1);
            uint8_t* bytes = reinterpret_cast<uint8_t*>(room.data());
            std::memcpy(bytes, good.data(), good.size());
            const size_t size = chance(20) ? static_cast<size_t>(roll(0, static_cast<int>(good.size()))) : good.size();
            for (int hits = roll(1, 4); hits > 0; hits--)
                bytes[chance(30) ? roll(0, 55) : roll(0, static_cast<int>(good.size()) - 1)] = static_cast<uint8_t>(roll(0, 255));
            // exactly as large as it says, so that a read past it shows
            std::unique_ptr<uint64_t[]> exact(new uint64_t[size / 8 + 1]);
            std::memcpy(exact.get(), bytes, size);
            ItemFile file;
            if (!itemfile_open(exact.get(), size, &file))
                continue;
            opened++;
            std::vector<uint32_t> memory(itemstore_memory_size(4000, 100) / 4 + 1);
            if (!itemstore_init(memory.data(), memory.size() * 4, 4000, 100, &file, static_cast<uint32_t>(i)))
                continue;
            for (int h = 0; h < file.holder_count; h++)
            {
                const ItemOwner owner = { h, false, { static_cast<uint32_t>(h), 0 } };
                if (chance(30))
                    itemstore_add(&owner, roll(0, file.item_count + file.list_count - 1), roll(1, 30));
                itemstore_each(
                    &owner,
                    [](void* to, int, int) {
                        ++*static_cast<long*>(to);
                        return true;
                    },
                    &things);
            }
        }
        std::printf("itemref: %d damaged files: %ld opened, %ld stacks in them; nothing read outside them\n", files, opened, things);
    }
}

int main(int argc, char** argv)
{
    std::string dir;
    int steps = 20000, seed = 1, damaged = 0;
    for (int i = 1; i < argc; i++)
    {
        const std::string arg = argv[i];
        if (arg == "--steps" && i + 1 < argc)
            steps = std::atoi(argv[++i]);
        else if (arg == "--seed" && i + 1 < argc)
            seed = std::atoi(argv[++i]);
        else if (arg == "--damage" && i + 1 < argc)
            damaged = std::atoi(argv[++i]);
        else
            dir = arg;
    }
    if (dir.empty())
    {
        std::printf("usage: itemref DIR [--steps N] [--seed S] [--damage N]\n");
        return 2;
    }
    rng.seed(static_cast<uint32_t>(seed));
    loadRecords(dir + "/world.esm");
    const std::vector<uint8_t> bytes = readFile(dir + "/items.bin");
    std::vector<uint64_t> aligned(bytes.size() / 8 + 1);
    std::memcpy(aligned.data(), bytes.data(), bytes.size());
    ItemFile file;
    if (!itemfile_open(aligned.data(), bytes.size(), &file))
    {
        std::printf("itemref: the converter's file doesn't open\n");
        return 1;
    }
    std::vector<uint32_t> memory(itemstore_memory_size(ITEMSTORE_STACKS, ITEMSTORE_STORES) / 4 + 1);
    itemstore_init(memory.data(), memory.size() * 4, ITEMSTORE_STACKS, ITEMSTORE_STORES, &file, 1);
    addPlaced("player", {}, true);
    std::vector<std::tuple<int, long, std::string>> refs;
    std::ifstream in(dir + "/placed.txt");
    int from;
    long number;
    std::string name;
    while (in >> from >> number && in.get() && std::getline(in, name))
        refs.push_back({ from, number, name });
    std::sort(refs.begin(), refs.end());
    for (const auto& [f, n, id] : refs)
        addPlaced(id, { static_cast<uint32_t>(n), static_cast<uint16_t>(f) }, false);
    startWorld(static_cast<uint32_t>(seed) * 7919u);

    long items = 0;
    compareItems<ESM::Potion>(items);
    compareItems<ESM::Apparatus>(items);
    compareItems<ESM::Armor>(items);
    compareItems<ESM::Book>(items);
    compareItems<ESM::Clothing>(items);
    compareItems<ESM::Ingredient>(items);
    compareItems<ESM::Light>(items);
    compareItems<ESM::Lockpick>(items);
    compareItems<ESM::Miscellaneous>(items);
    compareItems<ESM::Probe>(items);
    compareItems<ESM::Repair>(items);
    compareItems<ESM::Weapon>(items);
    compareStores();
    std::printf("itemref: %ld items, %zu lists, %zu who hold them, %zu placed: %ld differ\n", items, s_lists.size(),
        s_holders.size(), placed.size(), s_different);
    compare(steps);
    if (damaged)
        damage(bytes, damaged);
    return s_different ? 1 : 0;
}

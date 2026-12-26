// dialref: OpenMW's own dialogue filter, condition reader, topic links and
// disposition (third_party/openmw/apps/openmw/mwdialogue and mwmechanics/
// mechanicsmanager_disposition.cpp) beside Guar's (source/game), over the
// same game: an ESM file for OpenMW's loaders, and what the converter made
// of it for Guar's.
//
//   dialref WORLD.esm DIALOGUE_DIR [--states N] [--seed S] [--texts 0|1]
//           [--damage N] [--talks N]
//
// Each state is a made-up moment of a game: someone to talk to, a player,
// quests, variables and places, with values taken from what the lines ask
// for. For every topic, both sides say which line it is. Then the topics
// both sides find in every text, and whole talks (talks.cpp). And damaged copies of the files, for
// Guar's side alone: it may refuse them or say odd things, but not read
// outside them (its part is built with the compiler's memory checks).
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <random>
#include <regex>
#include <set>
#include <sstream>
#include <unordered_map>

#include "mwdialogue/filter.hpp"
#include "mwdialogue/keywordsearch.hpp"

#include "dialref.hpp"
#include "mwdialogue/dialoguemanagerimp.hpp"
#include "mwdialogue/journalimp.hpp"

namespace dialref
{
    using Misc::StringUtils::ciEqual;
    std::string lower(std::string s)
    {
        for (char& c : s)
            if (c >= 'A' && c <= 'Z')
                c += 32;
        return s;
    }

    // ---- the game, as OpenMW's loaders read it ----------------------------

    struct Record
    {
        std::string type;
        std::vector<uint8_t> data;
    };

    Game game;

    std::string text(ESM::ESMReader& esm) { return esm.getHString(); }

    void readScript(const std::string& name, const std::string& source)
    {
        static const std::regex declaration(R"(^\s*(short|long|float)\s+"?([^\s;"]+))", std::regex::icase);
        Compiler::Locals& locals = game.scripts[lower(name)];
        std::istringstream lines(source);
        for (std::string line; std::getline(lines, line);)
        {
            std::smatch m;
            if (std::regex_search(line, m, declaration) && locals.getType(lower(m[2])) == ' ')
                locals.declare(lower(m[1])[0], lower(m[2]));
        }
    }

    void load(const char* path)
    {
        std::ifstream in(path, std::ios::binary);
        const std::vector<uint8_t> all{ std::istreambuf_iterator<char>(in), {} };
        const auto u32 = [&](size_t at) {
            uint32_t v;
            std::memcpy(&v, &all[at], 4);
            return v;
        };
        ESM::Dialogue* dialogue = nullptr;
        for (size_t at = 0; at + 16 <= all.size();)
        {
            const uint32_t type = u32(at), size = u32(at + 4);
            ESM::ESMReader esm(&all[at + 16], size);
            at += 16 + size;
            if (type == ESM::fourCC("DIAL"))
            {
                ESM::Dialogue d{};
                d.mType = ESM::Dialogue::Topic;
                while (esm.hasMoreSubs())
                {
                    esm.getSubName();
                    if (esm.retSubName().toInt() == ESM::SREC_NAME)
                        d.mStringId = text(esm);
                    else if (esm.retSubName().toInt() == ESM::fourCC("DATA") && esm.size() > 0)
                        d.mType = static_cast<ESM::Dialogue::Type>(esm.data()[0]);
                }
                d.mId = ESM::RefId::stringRefId(d.mStringId);
                dialogue = &(game.dialogues[d.mId] = d);
            }
            else if (type == ESM::fourCC("INFO") && dialogue)
            {
                ESM::DialInfo info;
                bool deleted = false;
                info.load(esm, deleted);
                dialogue->mInfo.push_back(info);
            }
            else if (type == ESM::REC_NPC_ || type == ESM::REC_CREA)
            {
                ESM::NPC npc;
                const bool person = type == ESM::REC_NPC_;
                while (esm.hasMoreSubs())
                {
                    esm.getSubName();
                    const uint32_t tag = esm.retSubName().toInt();
                    if (tag == ESM::SREC_NAME)
                        npc.mId = esm.getRefId();
                    else if (tag == ESM::fourCC("SCRI"))
                        npc.mScript = esm.getRefId();
                    else if (person && tag == ESM::fourCC("RNAM"))
                        npc.mRace = esm.getRefId();
                    else if (person && tag == ESM::fourCC("CNAM"))
                        npc.mClass = esm.getRefId();
                    else if (person && tag == ESM::fourCC("ANAM"))
                        npc.mFaction = esm.getRefId();
                    else if (person && tag == ESM::fourCC("FLAG"))
                        npc.mFlags = esm.data()[0];
                    else if (tag == ESM::fourCC("NPDT"))
                    {
                        int16_t level = 0;
                        std::memcpy(&level, esm.data(), 2);
                        const bool whole = esm.size() >= 52;
                        if (person)
                        {
                            npc.mLevel = level;
                            npc.mReputation = esm.data()[whole ? 45 : 3];
                            npc.mRank = static_cast<int8_t>(esm.data()[whole ? 46 : 4]);
                        }
                        else
                            std::memcpy(&npc.mLevel, esm.data() + 4, 4);
                    }
                }
                game.speakers.push_back(npc);
                game.isNpc.push_back(person);
            }
            else if (type == ESM::fourCC("FACT"))
            {
                ESM::Faction f;
                std::string other;
                while (esm.hasMoreSubs())
                {
                    esm.getSubName();
                    const uint32_t tag = esm.retSubName().toInt();
                    int32_t v[60];
                    if (tag == ESM::SREC_NAME)
                        f.mId = esm.getRefId();
                    else if (tag == ESM::fourCC("ANAM"))
                        other = text(esm);
                    else if (tag == ESM::fourCC("INTV"))
                    {
                        std::memcpy(v, esm.data(), 4);
                        auto [it, added] = f.mReactions.emplace(ESM::RefId::stringRefId(other), v[0]);
                        if (!added && it->second > v[0])
                            it->second = v[0];
                    }
                    else if (tag == ESM::fourCC("FADT") && esm.size() >= sizeof v)
                    {
                        std::memcpy(v, esm.data(), sizeof v);
                        for (int i = 0; i < 2; i++)
                            f.mData.mAttribute.push_back(ESM::Attribute::indexToRefId(v[i]));
                        for (int r = 0; r < 10; r++)
                            f.mData.mRankData.push_back(
                                { v[2 + 5 * r], v[3 + 5 * r], v[4 + 5 * r], v[5 + 5 * r], v[6 + 5 * r] });
                        for (int i = 0; i < 7; i++)
                            f.mData.mSkills.push_back(ESM::Skill::indexToRefId(v[52 + i]));
                    }
                }
                game.factions[f.mId] = f;
            }
            else if (type == ESM::fourCC("GLOB") || type == ESM::fourCC("SCPT"))
            {
                std::string name, body;
                while (esm.hasMoreSubs())
                {
                    esm.getSubName();
                    const uint32_t tag = esm.retSubName().toInt();
                    if (tag == ESM::SREC_NAME || tag == ESM::fourCC("SCHD"))
                        name = text(esm).substr(0, 32);
                    else if (tag == ESM::fourCC("FNAM") || tag == ESM::fourCC("SCTX"))
                        body = std::string(reinterpret_cast<const char*>(esm.data()), esm.size());
                }
                if (type == ESM::fourCC("GLOB"))
                    game.globals[lower(name)] = body.empty() ? ' ' : body[0];
                else
                    readScript(name, body);
            }
        }
        std::set<std::string> races, cells;
        for (auto& [id, d] : game.dialogues)
        {
            int n = 0;
            for (const ESM::DialInfo& info : d.mInfo)
            {
                game.order[&info] = n++;
                if (d.mType != ESM::Dialogue::Topic && d.mType != ESM::Dialogue::Greeting
                    && d.mType != ESM::Dialogue::Persuasion)
                    continue;
                game.lines[lower(info.mActor.getRefIdString())]++;
                if (!info.mCell.empty())
                    cells.insert(info.mCell.getRefIdString());
                for (const ESM::DialogueCondition& c : info.mSelects)
                {
                    const int value = std::visit([](auto v) { return static_cast<int>(v); }, c.mValue);
                    game.asked[{ c.mFunction, lower(c.mVariable) }].push_back(value);
                    if (c.mFunction == ESM::DialogueCondition::Function_NotCell)
                        cells.insert(c.mVariable);
                }
            }
        }
        for (const ESM::NPC& n : game.speakers)
            if (!n.mRace.empty())
                races.insert(lower(n.mRace.getRefIdString()));
        for (const std::string& r : races)
            game.races.push_back(ESM::RefId::stringRefId(r));
        cells.insert("Nowhere at all");
        for (const std::string& c : cells)
            game.cells.push_back(ESM::RefId::stringRefId(c));
    }
}

// ---- one made-up moment --------------------------------------------------

namespace dialref
{
    State* now = nullptr;

    // The value something the lines ask about has now: one they compare it
    // with, or beside it, or 0.
    int valueOf(int function, const std::string& name)
    {
        auto it = game.asked.find({ function, name });
        uint64_t h = now->salt ^ (static_cast<uint64_t>(function) << 56);
        for (char c : name)
            h = (h ^ static_cast<uint8_t>(c)) * 0x100000001b3ull;
        h ^= h >> 29;
        h *= 0xbf58476d1ce4e5b9ull;
        h ^= h >> 32;
        if (it == game.asked.end() || h % 4 == 0)
            return 0;
        const std::vector<int>& values = it->second;
        return values[(h >> 8) % values.size()] + static_cast<int>((h >> 40) % 3) - 1;
    }
}

using dialref::game;
using dialref::lower;
using dialref::now;
using dialref::valueOf;

MWWorld::Ptr MWMechanics::getPlayer()
{
    return MWWorld::Ptr(&now->player);
}
bool MWMechanics::isAggressive(const MWWorld::Ptr&, const MWWorld::Ptr&)
{
    return now->aggressive;
}
MWMechanics::NpcStats& MWWorld::Class::getNpcStats(const Ptr& ptr) const
{
    static MWMechanics::NpcStats fought;
    fought.mWerewolf = ptr.thing()->mWerewolf;
    return ptr.thing() == &now->player ? now->playerStats : ptr.thing() == &now->speaker ? now->speakerStats : fought;
}
MWWorld::InventoryStore MWWorld::Class::getInventoryStore(const Ptr&) const
{
    return { &now->worn };
}
int MWWorld::ContainerStore::count(const ESM::RefId& id) const
{
    return valueOf(ESM::DialogueCondition::Function_Item, lower(id.getRefIdString()));
}
bool MWBase::World::isCellExterior() const
{
    return now->exterior;
}
bool MWBase::World::isCellQuasiExterior() const
{
    return now->quasi;
}
char MWBase::World::getGlobalVariableType(std::string_view name) const
{
    auto it = game.globals.find(lower(std::string(name)));
    return it == game.globals.end() ? ' ' : it->second;
}
float MWBase::World::getGlobalFloat(std::string_view name) const
{
    if (now->talk)
        return now->globals[lower(std::string(name))];
    return static_cast<float>(valueOf(ESM::DialogueCondition::Function_Global, lower(std::string(name))));
}
int MWBase::World::getCurrentWeatherScriptId() const
{
    return now->weather;
}
Misc::Rng::Generator& MWBase::World::getPrng() const
{
    static Misc::Rng::Generator rng;
    return rng;
}
int Misc::Rng::roll0to99(Generator&)
{
    return 50;
}
int MWBase::MechanicsManager::getDerivedDisposition(const MWWorld::Ptr& ptr, bool clamp) const
{
    return now->talk ? MWMechanics::MechanicsManager().getDerivedDisposition(ptr, clamp) : now->disposition;
}
void MWBase::MechanicsManager::getPersuasionDispositionChange(
    const MWWorld::Ptr& npc, PersuasionType type, bool& success, int& tempChange, int& permChange) const
{
    MWMechanics::MechanicsManager().getPersuasionDispositionChange(npc, type, success, tempChange, permChange);
}
void MWBase::WindowManager::messageBox(std::string_view message) const
{
    now->shown.emplace_back(message);
}
void MWBase::WindowManager::pushGuiMode(MWGui::GuiMode, const MWWorld::Ptr&) const
{
    now->shown.emplace_back("(greets)");
}
int MWBase::MechanicsManager::countDeaths(const ESM::RefId& id) const
{
    return valueOf(ESM::DialogueCondition::Function_Dead, lower(id.getRefIdString()));
}
bool MWBase::MechanicsManager::awarenessCheck(const MWWorld::Ptr&, const MWWorld::Ptr&) const
{
    return now->aware;
}
const Compiler::Locals& MWBase::ScriptManager::getLocals(const ESM::RefId& script) const
{
    return game.scripts[lower(script.getRefIdString())];
}
template <>
const ESM::Faction* MWWorld::Store<ESM::Faction>::find(const ESM::RefId& id) const
{
    return &game.factions.at(id);
}
template <>
const ESM::Dialogue* MWWorld::Store<ESM::Dialogue>::find(const ESM::RefId& id) const
{
    return &game.dialogues.at(id);
}
template <>
const ESM::Dialogue* MWWorld::Store<ESM::Dialogue>::search(const ESM::RefId& id) const
{
    auto it = game.dialogues.find(id);
    return it == game.dialogues.end() ? nullptr : &it->second;
}
template <>
MWWorld::Store<ESM::Dialogue>::Iterator MWWorld::Store<ESM::Dialogue>::begin() const
{
    return { game.dialogues.begin() };
}
template <>
MWWorld::Store<ESM::Dialogue>::Iterator MWWorld::Store<ESM::Dialogue>::end() const
{
    return { game.dialogues.end() };
}
template <>
const ESM::GameSetting* MWWorld::Store<ESM::GameSetting>::find(const ESM::RefId& id) const
{
    static std::map<std::string, ESM::GameSetting> settings;
    ESM::GameSetting& s = settings[id.getRefIdString()];
    s.mValue.mFloat = now->settings[id.getRefIdString()];
    return &s;
}

namespace
{
    // Of a moment no script changes: how far quests are is made up too, and
    // the factions feel as they do now.
    struct AskedJournal : MWDialogue::Journal
    {
        int getJournalIndex(const ESM::RefId& id) const override
        {
            return valueOf(ESM::DialogueCondition::Function_Journal, lower(id.getRefIdString()));
        }
    };

    struct AskedDialogue : MWDialogue::DialogueManager
    {
        using MWDialogue::DialogueManager::DialogueManager;
        int getFactionReaction(const ESM::RefId& faction1, const ESM::RefId& faction2) const override
        {
            if (auto it = now->reactions.find({ faction1, faction2 }); it != now->reactions.end())
                return it->second;
            auto faction = game.factions.find(faction1);
            if (faction == game.factions.end())
                return 0;
            auto it = faction->second.mReactions.find(faction2);
            return it == faction->second.mReactions.end() ? 0 : it->second;
        }
    };
}

namespace dialref
{
    // ---- Guar's side --------------------------------------------------------

    Guar guar;

    std::vector<uint8_t> readFile(const std::string& path)
    {
        std::ifstream in(path, std::ios::binary);
        return { std::istreambuf_iterator<char>(in), {} };
    }

    bool openGuar(const std::string& dir)
    {
        const std::vector<uint8_t> common = readFile(dir + "/dialogue/common.gdl");
        guar.speakers = readFile(dir + "/dialogue/speakers.bin");
        guar.answers = readFile(dir + "/dialogue/answers.bin");
        guar.quests = dir + "/dialogue/quests.bin";
        guar.common.resize(common.size() / 8 + 1);
        std::memcpy(guar.common.data(), common.data(), common.size());
        return dialoguefile_open(guar.common.data(), common.size(), &guar.file);
    }

    bool openSpeaker(const std::string& id)
    {
        const SpeakerIndex* at = dialoguefile_speaker(&guar.file, pack_hash(id.c_str()));
        if (!at || at->offset + at->size > guar.speakers.size())
            return false;
        guar.speaker.assign(at->size / 8 + 1, 0);
        std::memcpy(guar.speaker.data(), &guar.speakers[at->offset], at->size);
        return dialoguefile_open_speaker(guar.speaker.data(), at->size, &guar.file, &guar.of);
    }

    int name(const ESM::RefId& id) { return id.empty() ? -1 : dialoguefile_find_name(&guar.file, id.getRefIdString().c_str()); }

    int askJournal(void*, const char* quest) { return valueOf(ESM::DialogueCondition::Function_Journal, quest); }
    int askItems(void*, const char* id) { return valueOf(ESM::DialogueCondition::Function_Item, id); }
    int askDead(void*, const char* id) { return valueOf(ESM::DialogueCondition::Function_Dead, id); }
    bool askGlobal(void*, const char* n, float* value)
    {
        if (!game.globals.count(n) || game.globals[n] == ' ')
            return false;
        *value = static_cast<float>(valueOf(ESM::DialogueCondition::Function_Global, n));
        return true;
    }
    char askLocal(void*, const char* n, DialogueValue* value)
    {
        const Compiler::Locals& defs = game.scripts[lower(now->speaker.mNpc.mBase->mScript.getRefIdString())];
        const char type = defs.getType(n);
        const MWScript::Locals& locals = now->speaker.mRefData.mLocals;
        if (type == ' ')
            return ' ';
        if (locals.isEmpty())
        {
            value->i = 0;
            return 's';
        }
        const int i = defs.getIndex(n);
        if (type == 'f')
            value->f = locals.mFloats[i];
        else
            value->i = type == 's' ? locals.mShorts[i] : locals.mLongs[i];
        return type;
    }
    int askReaction(void*, int faction, int towards)
    {
        const auto id = [](int n) { return ESM::RefId::stringRefId(dialoguefile_name(&guar.file, n)); };
        if (auto it = now->reactions.find({ id(faction), id(towards) }); it != now->reactions.end())
            return it->second;
        const DialogueFaction* f = dialoguefile_faction(&guar.file, faction);
        for (int i = 0; f && i < f->reactions; i++)
            if (guar.file.reactions[f->first_reaction + i].towards == towards)
                return guar.file.reactions[f->first_reaction + i].reaction;
        return 0;
    }

    // ---- making moments up -------------------------------------------------

    std::mt19937 rng;
    int roll(int low, int high) { return std::uniform_int_distribution<int>(low, high)(rng); }
    bool chance(int percent) { return roll(1, 100) <= percent; }

    std::string somewhere()
    {
        std::string cell = game.cells[roll(0, static_cast<int>(game.cells.size()) - 1)].getRefIdString();
        if (chance(30))
            cell += ", Back Room";
        if (chance(20))
            cell = lower(cell);
        return cell;
    }

    // Values a stat has: most often one the lines ask for.
    int stat(int function, int low, int high)
    {
        auto it = game.asked.find({ function, "" });
        if (it != game.asked.end() && chance(60))
            return std::clamp(it->second[roll(0, static_cast<int>(it->second.size()) - 1)] + roll(-1, 1), low, high);
        return roll(low, high);
    }

    void makeUp(State& s, size_t who)
    {
        using C = ESM::DialogueCondition;
        s = State();
        now = &s;
        s.salt = (static_cast<uint64_t>(rng()) << 32) | rng();
        const ESM::NPC& npc = game.speakers[who];
        s.playerCell.mName = somewhere();
        s.speakerCell.mName = chance(70) ? s.playerCell.mName : somewhere();
        s.exterior = chance(50);
        s.quasi = !s.exterior && chance(20);
        s.weather = roll(0, 9);
        s.aware = chance(50);
        s.aggressive = chance(20);
        s.talkedTo = chance(50);
        s.disposition = chance(50) ? roll(0, 100) : 5 * roll(0, 20);
        s.choice = chance(75) ? -1 : roll(0, 8);

        s.playerRecord.mId = ESM::RefId::stringRefId("player");
        s.playerRecord.mRace = chance(25) && !npc.mRace.empty()
            ? npc.mRace
            : game.races[roll(0, static_cast<int>(game.races.size()) - 1)];
        s.playerRecord.mFlags = roll(0, 1);
        s.player = { .mType = ESM::REC_NPC_, .mCellRef = { s.playerRecord.mId }, .mRefData = {}, .mNpc = { &s.playerRecord },
            .mCell = &s.playerCell, .mValue = 0, .mState = &s, .mPlayer = true };
        s.speaker = { .mType = game.isNpc[who] ? ESM::REC_NPC_ : ESM::REC_CREA, .mCellRef = { npc.mId }, .mRefData = {},
            .mNpc = { &npc }, .mCell = &s.speakerCell, .mValue = 0, .mState = &s };
        s.target = { .mType = chance(50) ? ESM::REC_NPC_ : ESM::REC_CREA, .mState = &s, .mWerewolf = chance(30) };
        if (s.target.mType == ESM::REC_CREA)
            s.target.mWerewolf = false;
        s.worn = { .mType = ESM::fourCC("CLOT"), .mValue = stat(C::Function_PcClothingModifier, 0, 1000), .mState = &s };

        MWMechanics::NpcStats& p = s.playerStats;
        for (int i = 0; i < 8; i++)
        {
            const int function = i == 0 ? C::Function_PcStrength : C::Function_PcIntelligence + i - 1;
            p.mAttributes[i].mModified = static_cast<float>(stat(function, 0, 120)) + (chance(20) ? 0.5f : 0.f);
            p.mAttributes[i].mBase = chance(70) ? p.mAttributes[i].mModified : static_cast<float>(roll(0, 100));
        }
        for (int i = 0; i < 27; i++)
        {
            p.mSkills[i].mModified = static_cast<float>(stat(C::Function_PcBlock + i, 0, 120)) + (chance(20) ? 0.5f : 0.f);
            p.mSkills[i].mBase = chance(70) ? p.mSkills[i].mModified : static_cast<float>(roll(0, 100));
        }
        p.mLevel = stat(C::Function_PcLevel, 1, 60);
        p.mReputation = stat(C::Function_PcReputation, 0, 100);
        p.mBounty = chance(60) ? 0 : stat(C::Function_PcCrimeLevel, 0, 6000);
        p.mWerewolfKills = stat(C::Function_PcWerewolfKills, 0, 20);
        p.mCommonDisease = chance(20);
        p.mBlightDisease = chance(15);
        p.mEffects.mCorprus = chance(10) ? 1.f : 0.f;
        p.mEffects.mVampirism = chance(10) ? 1.f : 0.f;
        p.mDrawState = chance(20) ? MWMechanics::DrawState::Weapon : MWMechanics::DrawState::Nothing;
        for (int i = 0; i < 3; i++)
            p.mDynamic[i] = { static_cast<float>(roll(0, 200)), static_cast<float>(roll(1, 200)) };
        std::vector<ESM::RefId> all;
        for (const auto& [id, f] : game.factions)
            all.push_back(id);
        const int joined = chance(30) || all.empty() ? 0 : roll(1, 5);
        for (int i = 0; i < joined; i++)
        {
            const ESM::RefId& id = chance(40) && !npc.mFaction.empty() && game.factions.count(npc.mFaction)
                ? npc.mFaction
                : all[roll(0, static_cast<int>(all.size()) - 1)];
            p.mFactions[id] = roll(0, 9);
            // Often just about enough for the next rank.
            const auto& ranks = game.factions[id].mData.mRankData;
            p.mFactionReputation[id] = chance(60) && !ranks.empty()
                ? ranks[std::min(p.mFactions[id] + 1, 9)].mFactReputation + roll(-1, 1)
                : roll(0, 120);
            p.mExpelled[id] = chance(20);
        }
        if (auto it = game.factions.find(npc.mFaction); it != game.factions.end() && chance(60))
        {
            // What the speaker's faction asks for, or nearly.
            const ESM::Faction& f = it->second;
            const int rank = std::min(std::max(p.getFactionRank(npc.mFaction), -1) + 1, 9);
            const ESM::Faction::RankData& r = f.mData.mRankData[rank];
            p.mAttributes[p.number(f.mData.mAttribute[0])].mBase = static_cast<float>(r.mAttribute1 + roll(-1, 1));
            if (!(f.mData.mAttribute[1] == f.mData.mAttribute[0]))
                p.mAttributes[p.number(f.mData.mAttribute[1])].mBase = static_cast<float>(r.mAttribute2 + roll(-1, 1));
            int good = 0;
            for (const ESM::RefId& skill : f.mData.mSkills)
                if (!skill.empty())
                    p.mSkills[p.number(skill)].mBase = good++ == 0 ? static_cast<float>(r.mPrimarySkill + roll(-1, 1))
                        : good <= 3 ? static_cast<float>(r.mFavouredSkill + roll(-1, 1))
                                    : static_cast<float>(roll(0, 20));
        }
        for (int i = chance(50) ? 0 : 3; i > 0 && !all.empty(); i--)
            s.reactions[{ chance(50) && !npc.mFaction.empty() ? npc.mFaction : all[roll(0, static_cast<int>(all.size()) - 1)],
                all[roll(0, static_cast<int>(all.size()) - 1)] }] = roll(-10, 10);

        MWMechanics::NpcStats& n = s.speakerStats;
        n.mLevel = npc.mLevel;
        n.mReputation = npc.mReputation;
        n.setAiSetting(MWMechanics::AiSetting::Fight, stat(C::Function_Fight, 0, 100));
        n.setAiSetting(MWMechanics::AiSetting::Hello, stat(C::Function_Hello, 0, 100));
        n.setAiSetting(MWMechanics::AiSetting::Alarm, stat(C::Function_Alarm, 0, 100));
        n.setAiSetting(MWMechanics::AiSetting::Flee, stat(C::Function_Flee, 0, 100));
        n.mDynamic[0] = { static_cast<float>(roll(0, 100)), static_cast<float>(roll(1, 100)) };
        n.mFriendlyHits = roll(0, 6);
        n.mAlarmed = chance(20);
        n.mAttacked = chance(20);
        n.mWerewolf = chance(10);
        n.mBaseDisposition = roll(0, 100);
        n.mEffects.mCharm = chance(20) ? static_cast<float>(roll(0, 50)) : 0.f;
        n.mSequence.mTarget = chance(20) ? &s.target : nullptr;
        const Compiler::Locals& defs = game.scripts[lower(npc.mScript.getRefIdString())];
        MWScript::Locals& locals = s.speaker.mRefData.mLocals;
        locals.mEmpty = chance(10);
        for (const std::string& v : defs.get('s'))
            locals.mShorts.push_back(static_cast<short>(valueOf(C::Function_Local, lower(v))));
        for (const std::string& v : defs.get('l'))
            locals.mLongs.push_back(valueOf(C::Function_Local, lower(v)));
        for (const std::string& v : defs.get('f'))
            locals.mFloats.push_back(static_cast<float>(valueOf(C::Function_Local, lower(v))) + (chance(20) ? 0.5f : 0.f));
        for (const char* setting : { "fDispRaceMod", "fDispPersonalityMult", "fDispPersonalityBase", "fDispFactionRankMult",
                 "fDispFactionRankBase", "fDispFactionMod", "fDispCrimeMod", "fDispDiseaseMod", "fDispWeaponDrawn" })
            s.settings[setting] = 0.f;
        // Morrowind's; the disposition's code reads each once and keeps it.
        s.settings["fDispRaceMod"] = 5.f;
        s.settings["fDispPersonalityMult"] = 0.5f;
        s.settings["fDispPersonalityBase"] = 50.f;
        s.settings["fDispFactionRankMult"] = 0.5f;
        s.settings["fDispFactionRankBase"] = 1.f;
        s.settings["fDispFactionMod"] = 3.f;
        s.settings["fDispCrimeMod"] = 0.03f;
        s.settings["fDispDiseaseMod"] = -10.f;
        s.settings["fDispWeaponDrawn"] = -5.f;
    }

    void toGuar(const State& s, DialoguePlayer& p, DialogueSpeaker& d)
    {
        p = DialoguePlayer();
        p.race = name(s.playerRecord.mRace);
        p.female = s.playerRecord.mFlags & ESM::NPC::Female;
        p.level = s.playerStats.mLevel;
        p.reputation = s.playerStats.mReputation;
        p.bounty = s.playerStats.mBounty;
        for (int i = 0; i < 8; i++)
        {
            p.attributes[i] = s.playerStats.mAttributes[i].mModified;
            p.base_attributes[i] = s.playerStats.mAttributes[i].mBase;
        }
        for (int i = 0; i < 27; i++)
        {
            p.skills[i] = s.playerStats.mSkills[i].mModified;
            p.base_skills[i] = s.playerStats.mSkills[i].mBase;
        }
        p.health = s.playerStats.mDynamic[0].mCurrent;
        p.most_health = s.playerStats.mDynamic[0].mMost;
        p.magicka = s.playerStats.mDynamic[1].mCurrent;
        p.fatigue = s.playerStats.mDynamic[2].mCurrent;
        p.clothing_value = s.worn.mValue;
        p.common_disease = s.playerStats.mCommonDisease;
        p.blight_disease = s.playerStats.mBlightDisease;
        p.corprus = s.playerStats.mEffects.mCorprus != 0.f;
        p.vampire = s.playerStats.mEffects.mVampirism > 0.f;
        p.werewolf_kills = s.playerStats.mWerewolfKills;
        for (const auto& [id, rank] : s.playerStats.mFactions)
        {
            DialogueMembership& m = p.factions[p.faction_count++];
            m.faction = name(id);
            m.rank = rank;
            m.reputation = s.playerStats.getFactionReputation(id);
            m.expelled = s.playerStats.getExpelled(id);
        }
        p.cell = s.playerCell.mName.c_str();
        p.outside = s.exterior || s.quasi;
        p.weather = s.weather;

        const MWMechanics::NpcStats& n = s.speakerStats;
        d = DialogueSpeaker();
        d.id = s.speaker.mCellRef.mRefId.getRefIdString().c_str();
        d.cell = s.speakerCell.mName.c_str();
        d.disposition = s.disposition;
        d.fight = n.mAiSettings[1].mModified;
        d.hello = n.mAiSettings[0].mModified;
        d.alarm = n.mAiSettings[3].mModified;
        d.flee = n.mAiSettings[2].mModified;
        d.health = n.mDynamic[0].mCurrent;
        d.most_health = n.mDynamic[0].mMost;
        d.friendly_hits = n.mFriendlyHits;
        d.target = !n.mSequence.mTarget ? 0
            : n.mSequence.mTarget->mType == ESM::REC_NPC_ && n.mSequence.mTarget->mWerewolf ? 2
            : n.mSequence.mTarget->mType == ESM::REC_CREA ? 1
                                                          : 0;
        d.talked_to = s.talkedTo;
        d.alarmed = n.mAlarmed;
        d.sees_player = s.aware;
        d.attacked = n.mAttacked;
        d.aggressive = s.aggressive;
        d.werewolf = n.mWerewolf;
        d.has_script = !s.speaker.mNpc.mBase->mScript.empty();
    }

    // ---- comparing ---------------------------------------------------------

    int compareStates(int states)
    {
        // Mostly those with lines of their own.
        std::vector<size_t> named, everyone;
        for (size_t i = 0; i < game.speakers.size(); i++)
        {
            const bool own = game.lines.count(lower(game.speakers[i].mId.getRefIdString())) != 0;
            if (own)
                named.push_back(i);
            if (own || game.isNpc[i])
                everyone.push_back(i);
        }
        std::vector<std::pair<const ESM::Dialogue*, int>> topics;
        for (const auto& [id, d] : game.dialogues)
            if (d.mType == ESM::Dialogue::Topic || d.mType == ESM::Dialogue::Greeting
                || d.mType == ESM::Dialogue::Persuasion)
                topics.push_back({ &d, dialoguefile_topic(&guar.file, id.getRefIdString().c_str()) });
        long asked = 0, said = 0, refused = 0, different = 0, dispositions = 0;
        std::set<const ESM::DialInfo*> heard;
        const DialogueWorld world = { nullptr, askJournal, askItems, askDead, askGlobal, askLocal, askReaction };
        const DispositionSettings settings = { 5.f, 0.5f, 50.f, 0.5f, 1.f, 3.f, 0.03f, -10.f, -5.f };
        for (int n = 0; n < states; n++)
        {
            static State s;
            const std::vector<size_t>& from = chance(80) && !named.empty() ? named : everyone;
            const size_t who = from[roll(0, static_cast<int>(from.size()) - 1)];
            makeUp(s, who);
            if (!openSpeaker(game.speakers[who].mId.getRefIdString()))
            {
                std::printf("dialref: Guar has nothing for %s\n", game.speakers[who].mId.getRefIdString().c_str());
                return 1;
            }
            DialoguePlayer player;
            DialogueSpeaker speaker;
            toGuar(s, player, speaker);
            const DialogueTalk talk = { &guar.file, &guar.of, &player, &speaker, &world, s.choice };
            const MWDialogue::Filter filter(MWWorld::Ptr(&s.speaker), s.choice, s.talkedTo);
            for (const auto& [dialogue, topic] : topics)
            {
                const bool service = ciEqual(dialogue->mStringId, "service refusal");
                const bool refusal = !service && chance(80);
                MWDialogue::Filter::Response theirs{};
                if (service)
                {
                    const auto all = filter.list(*dialogue, false, false, true);
                    if (!all.empty())
                        theirs = all[0];
                }
                else
                    theirs = filter.search(*dialogue, refusal);
                const DialogueFound ours = dialoguefilter_search(&talk, topic, refusal, service);
                asked++;
                const bool same = (theirs.second == nullptr) == (ours.line == nullptr)
                    && (!ours.line
                        || (ciEqual(theirs.first->mStringId, dialoguefile_title(&guar.file, ours.topic))
                            && game.order[theirs.second] == ours.line->order && ours.line->topic == ours.topic));
                if (theirs.second)
                {
                    said++;
                    heard.insert(theirs.second);
                    refused += theirs.first != dialogue;
                }
                if (!same && different++ < 10)
                    std::printf("  %s about \"%s\": OpenMW %s line %d, Guar %s line %d\n",
                        game.speakers[who].mId.getRefIdString().c_str(), dialogue->mStringId.c_str(),
                        theirs.first ? theirs.first->mStringId.c_str() : "nothing",
                        theirs.second ? game.order[theirs.second] : -1,
                        ours.line ? dialoguefile_title(&guar.file, ours.topic) : "nothing",
                        ours.line ? ours.line->order : -1);
            }
            if (game.isNpc[who])
                for (const bool clamp : { true, false })
                {
                    MWMechanics::MechanicsManager mechanics;
                    const int theirs = mechanics.getDerivedDisposition(MWWorld::Ptr(&s.speaker), clamp);
                    const int ours = dialoguefilter_disposition(&talk, s.speakerStats.mBaseDisposition,
                        s.playerStats.mDrawState == MWMechanics::DrawState::Weapon, s.speakerStats.mEffects.mCharm, &settings,
                        clamp);
                    dispositions++;
                    if (theirs != ours && different++ < 10)
                        std::printf("  %s's disposition: OpenMW %d, Guar %d\n",
                            game.speakers[who].mId.getRefIdString().c_str(), theirs, ours);
                }
        }
        std::printf("dialref: %ld questions in %d moments: %ld answered (%ld refused), by %zu different lines; %ld "
                    "dispositions; %ld differ\n",
            asked, states, said, refused, heard.size(), dispositions, different);
        return different != 0;
    }

    int compareTexts()
    {
        const Translation::Storage storage;
        MWDialogue::KeywordSearch everything;
        std::vector<std::pair<std::string, int>> topics;
        for (const auto& [id, d] : game.dialogues)
        {
            everything.seed(d.mStringId, d.mStringId);
            topics.push_back({ d.mStringId, dialoguefile_topic(&guar.file, d.mStringId.c_str()) });
        }
        long texts = 0, links = 0, different = 0;
        for (const auto& [id, d] : game.dialogues)
            for (const ESM::DialInfo& info : d.mInfo)
            {
                std::string text = info.mResponse;
                if (chance(5) && text.size() > 8) // as a translated game marks them
                {
                    const std::string& t = topics[roll(0, static_cast<int>(topics.size()) - 1)].first;
                    text.insert(roll(0, static_cast<int>(text.size())), "@" + t + (chance(30) ? "\x7f#" : "#"));
                }
                std::vector<uint8_t> only((topics.size() + 7) / 8 + 1, 0);
                const bool some = chance(30);
                MWDialogue::KeywordSearch few;
                if (some)
                    for (const auto& [title, topic] : topics)
                        if (chance(10))
                        {
                            few.seed(title, title);
                            only[topic / 8] |= 1 << topic % 8;
                        }
                const auto theirs = (some ? few : everything).parseHyperText(text, storage);
                TopicLink ours[128];
                const int count = topiclinks_find(&guar.file, some ? only.data() : nullptr, text.c_str(), ours, 128);
                texts++;
                links += static_cast<long>(theirs.size());
                bool same = count == static_cast<int>(theirs.size());
                for (int i = 0; same && i < count; i++)
                {
                    const auto& m = theirs[i];
                    const std::string shown(text.begin() + ours[i].shown_start, text.begin() + ours[i].shown_end);
                    const bool known = ours[i].topic >= 0;
                    same = m.mBeg - text.begin() == ours[i].start && m.mEnd - text.begin() == ours[i].end
                        && std::string(m.getDisplayName()) == shown
                        && (known ? ciEqual(m.mTopicId, dialoguefile_title(&guar.file, ours[i].topic))
                                  // marked, but no topic of those looked for
                                  : m.mExplicit
                                    && (some || dialoguefile_topic(&guar.file, m.mTopicId.c_str()) < 0));
                }
                if (!same && different++ < 10)
                    std::printf("  \"%s\": OpenMW finds %zu, Guar %d\n", text.c_str(), theirs.size(), count);
            }
        std::printf("dialref: %ld texts, %ld topics named in them; %ld texts differ\n", texts, links, different);
        return different != 0;
    }
}

namespace dialref
{
    // A copy with a few bytes changed or its end missing, exactly as long as
    // it is, so that reading past it is noticed.
    std::vector<uint8_t> damaged(const std::vector<uint8_t>& whole, size_t at, size_t size)
    {
        std::vector<uint8_t> copy(whole.begin() + at, whole.begin() + at + size);
        if (chance(10))
            copy.resize(roll(0, static_cast<int>(size)));
        for (int i = roll(0, 6); i > 0 && !copy.empty(); i--)
        {
            // Mostly near the start, where the sizes are.
            const int from = chance(60) ? std::min<int>(200, copy.size()) : static_cast<int>(copy.size());
            copy[roll(0, from - 1)] = static_cast<uint8_t>(chance(50) ? roll(0, 255) : roll(0, 3) * 85);
        }
        return copy;
    }

    int openDamaged(const std::string& dir, int times)
    {
        const std::vector<uint8_t> common = readFile(dir + "/dialogue/common.gdl");
        int opened = 0, spoke = 0, answered = 0;
        const DialogueWorld world = { nullptr, askJournal, askItems, askDead, askGlobal, askLocal, askReaction };
        for (int n = 0; n < times; n++)
        {
            static State s;
            const size_t who = roll(0, static_cast<int>(game.speakers.size()) - 1);
            makeUp(s, who);
            const std::string id = game.speakers[who].mId.getRefIdString();
            std::vector<uint8_t> file = damaged(common, 0, common.size());
            if (!dialoguefile_open(file.data(), file.size(), &guar.file))
                continue;
            opened++;
            const SpeakerIndex* at = dialoguefile_speaker(&guar.file, pack_hash(id.c_str()));
            if (!at || at->offset > guar.speakers.size() || at->size > guar.speakers.size() - at->offset)
                continue;
            std::vector<uint8_t> speaker = damaged(guar.speakers, at->offset, at->size);
            if (!dialoguefile_open_speaker(speaker.data(), speaker.size(), &guar.file, &guar.of))
                continue;
            spoke++;
            DialoguePlayer player;
            DialogueSpeaker now;
            toGuar(s, player, now);
            const DialogueTalk talk = { &guar.file, &guar.of, &player, &now, &world, s.choice };
            for (int topic = -1; topic <= guar.file.topic_count; topic++)
            {
                const DialogueFound found = dialoguefilter_search(&talk, topic, true, false);
                TopicLink links[128];
                topiclinks_find(&guar.file, nullptr, dialoguefile_title(&guar.file, topic), links, 128);
                if (!found.line || found.line->answer > guar.answers.size()
                    || found.line->answer_size > guar.answers.size() - found.line->answer)
                    continue;
                const std::vector<uint8_t> answer = damaged(guar.answers, found.line->answer, found.line->answer_size);
                DialogueAnswer said;
                if (dialoguefile_answer(answer.data(), answer.size(), roll(0, 1), &said))
                    answered += 1 + static_cast<int>(std::strlen(said.text) == 0 && said.program_size > 0);
            }
        }
        std::printf("dialref: %d damaged files: %d opened, %d speakers, %d answers; nothing read outside them\n", times,
            opened, spoke, answered);
        return 0;
    }
}

int main(int argc, char** argv)
{
    using namespace dialref;
    int states = 2000, texts = 1, damage = 0, talks = 0;
    unsigned seed = 1;
    std::vector<std::string> files;
    for (int i = 1; i < argc; i++)
    {
        const std::string a = argv[i];
        if (a == "--states" && i + 1 < argc)
            states = std::atoi(argv[++i]);
        else if (a == "--seed" && i + 1 < argc)
            seed = std::strtoul(argv[++i], nullptr, 10);
        else if (a == "--texts" && i + 1 < argc)
            texts = std::atoi(argv[++i]);
        else if (a == "--damage" && i + 1 < argc)
            damage = std::atoi(argv[++i]);
        else if (a == "--talks" && i + 1 < argc)
            talks = std::atoi(argv[++i]);
        else
            files.push_back(a);
    }
    if (files.size() != 2)
    {
        std::fprintf(stderr,
            "usage: dialref WORLD.esm DIALOGUE_DIR [--states N] [--seed S] [--texts 0|1] [--damage N] [--talks N]\n");
        return 2;
    }
    load(files[0].c_str());
    if (!openGuar(files[1]))
    {
        std::fprintf(stderr, "dialref: Guar can't read %s's dialogue files\n", files[1].c_str());
        return 1;
    }
    size_t lines = 0;
    for (const auto& [id, d] : game.dialogues)
        lines += d.mInfo.size();
    std::printf("dialref: %zu topics with %zu lines, %zu speakers, %zu factions\n", game.dialogues.size(), lines,
        game.speakers.size(), game.factions.size());
    rng.seed(seed);
    static AskedJournal journal;
    static Compiler::Extensions extensions;
    static Translation::Storage translations;
    static AskedDialogue dialogue(extensions, translations);
    MWBase::Environment::get().mJournal = &journal;
    MWBase::Environment::get().mDialogue = &dialogue;
    int differ = compareStates(states) | (texts ? compareTexts() : 0);
    differ |= talks ? compareTalks(talks) : 0;
    MWBase::Environment::get().mJournal = &journal;
    MWBase::Environment::get().mDialogue = &dialogue;
    return differ | (damage ? openDamaged(files[1], damage) : 0);
}

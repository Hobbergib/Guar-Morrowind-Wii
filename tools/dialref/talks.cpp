// Whole talks: OpenMW's DialogueManager and Journal, its script functions
// (mwscript/dialogueextensions.cpp), its compiler and its interpreter on one
// side; on the other Guar's talk, journal, script functions and interpreter,
// with what the converter made of the same game. Made-up games of many talks,
// in which someone asks about this and that and answers questions: after each
// step both must have said the same, and offer the same. After each talk the
// journal's window must have the same to show: OpenMW's JournalViewModel
// (mwgui/journalviewmodel.cpp) beside Guar's journalbook.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <set>

#include <components/compiler/extensions0.hpp>
#include <components/compiler/opcodes.hpp>
#include <components/interpreter/defines.hpp>
#include <components/interpreter/installopcodes.hpp>
#include <components/interpreter/interpreter.hpp>
#include <components/interpreter/opcodes.hpp>
#include <components/interpreter/runtime.hpp>

#include "dialref.hpp"
#include "mwdialogue/dialoguemanagerimp.hpp"
#include "mwdialogue/journalimp.hpp"
#include "mwgui/journalviewmodel.hpp"

extern "C" {
#include "core/log.h"
#include "game/journal.h"
#include "game/journalbook.h"
#include "game/talk.h"
#include "game/talking.h"
#include "game/topiclinks.h"
#include "script/scriptfmt.h"
#include "script/scriptlocals.h"
#include "script/scriptops.h"
#include "script/scripttalk.h"
#include "script/scriptvm.h"
}

using dialref::chance;
using dialref::game;
using dialref::guar;
using dialref::lower;
using dialref::now;
using dialref::roll;

// ---- OpenMW's side: what its scripts run with ------------------------------

std::pair<char, bool> MWScript::CompilerContext::getMemberType(const std::string&, const ESM::RefId&) const
{
    return { ' ', false };
}
bool MWScript::CompilerContext::isId(const ESM::RefId& id) const
{
    // As the converter tells its compiler: people and creatures here.
    static const std::set<std::string> ids = [] {
        std::set<std::string> all;
        for (const ESM::NPC& n : game.speakers)
            all.insert(lower(n.mId.getRefIdString()));
        return all;
    }();
    return ids.count(lower(id.getRefIdString())) != 0;
}
void MWScript::InterpreterContext::messageBox(std::string_view message, const std::vector<std::string>&)
{
    now->shown.emplace_back(message);
}
int MWScript::InterpreterContext::getGlobalShort(std::string_view name) const
{
    return static_cast<int>(getGlobalFloat(name));
}
float MWScript::InterpreterContext::getGlobalFloat(std::string_view name) const
{
    return now->globals[lower(std::string(name))];
}
void MWScript::InterpreterContext::setGlobalShort(std::string_view name, int value)
{
    now->globals[lower(std::string(name))] = static_cast<float>(value);
}
void MWScript::InterpreterContext::setGlobalFloat(std::string_view name, float value)
{
    now->globals[lower(std::string(name))] = value;
}
MWWorld::Ptr MWScript::ImplicitRef::operator()(Interpreter::Runtime& runtime, bool, bool) const
{
    return static_cast<InterpreterContext&>(runtime.getContext()).getReference();
}
MWWorld::Ptr MWScript::ExplicitRef::operator()(Interpreter::Runtime& runtime, bool required, bool) const
{
    runtime.getStringLiteral(runtime[0].mInteger);
    runtime.pop();
    if (required)
        throw std::runtime_error("nobody of that name here");
    return {};
}

namespace
{
    // statsextensions.cpp's, whose other functions reach for the whole game.
    template <class R, int Kind> // 0 GetDisposition, 1 SetDisposition, 2 ModDisposition
    struct OpDisposition : Interpreter::Opcode0
    {
        void execute(Interpreter::Runtime& runtime) override
        {
            MWWorld::Ptr ptr = R()(runtime);
            if (Kind == 0)
            {
                runtime.push(ptr.getClass().isNpc()
                        ? MWBase::Environment::get().getMechanicsManager()->getDerivedDisposition(ptr)
                        : 0);
                return;
            }
            const Interpreter::Type_Integer value = runtime[0].mInteger;
            runtime.pop();
            MWMechanics::NpcStats& stats = ptr.getClass().getNpcStats(ptr);
            if (ptr.getClass().isNpc())
                stats.setBaseDisposition(Kind == 2 ? stats.getBaseDisposition() + value : value);
        }
    };
}

void MWScript::installOpcodes(Interpreter::Interpreter& interpreter)
{
    Interpreter::installOpcodes(interpreter);
    Dialogue::installOpcodes(interpreter);
    using namespace Compiler;
    interpreter.installSegment5<OpDisposition<ImplicitRef, 0>>(Stats::opcodeGetDisposition);
    interpreter.installSegment5<OpDisposition<ExplicitRef, 0>>(Stats::opcodeGetDispositionExplicit);
    interpreter.installSegment5<OpDisposition<ImplicitRef, 1>>(Stats::opcodeSetDisposition);
    interpreter.installSegment5<OpDisposition<ExplicitRef, 1>>(Stats::opcodeSetDispositionExplicit);
    interpreter.installSegment5<OpDisposition<ImplicitRef, 2>>(Stats::opcodeModDisposition);
    interpreter.installSegment5<OpDisposition<ExplicitRef, 2>>(Stats::opcodeModDispositionExplicit);
}

namespace
{
    using Said = std::vector<std::pair<std::string, std::string>>; // title and text

    struct Callback : MWBase::DialogueManager::ResponseCallback
    {
        Said said;
        void addResponse(std::string_view title, std::string_view text) override { said.push_back({ std::string(title), std::string(text) }); }
    };

    // ---- Guar's side --------------------------------------------------------

    // What a talk changes, Guar's own copy of it.
    struct Mine
    {
        std::map<std::string, float> globals;
        MWScript::Locals locals;
        int feelings = 0;
        bool talked = false;
        Said said;
        std::vector<std::string> shown;
        DialoguePlayer player;
        DialogueSpeaker speaker;
        Talk talk;
    } mine;

    const DispositionSettings k_settings = { 5.f, 0.5f, 50.f, 0.5f, 1.f, 3.f, 0.03f, -10.f, -5.f };

    int journalNow(void*, const char* quest) { return journal_index(journal_quest(quest)); }
    bool globalNow(void*, const char* name, float* value)
    {
        auto it = mine.globals.find(name);
        if (it == mine.globals.end())
            return false;
        *value = it->second;
        return true;
    }
    char localNow(void*, const char* name, DialogueValue* value)
    {
        const Compiler::Locals& defs = game.scripts[lower(now->speaker.mNpc.mBase->mScript.getRefIdString())];
        const char type = defs.getType(name);
        const int i = type == ' ' ? 0 : defs.getIndex(name);
        if (type == 'f')
            value->f = mine.locals.mFloats[i];
        else if (type != ' ')
            value->i = type == 's' ? mine.locals.mShorts[i] : mine.locals.mLongs[i];
        return type;
    }
    const DialogueWorld k_world
        = { nullptr, journalNow, dialref::askItems, dialref::askDead, globalNow, localNow, dialref::askReaction };

    int feels()
    {
        const DialogueTalk talk = { &guar.file, &guar.of, &mine.player, &mine.speaker, &k_world, -1 };
        return dialoguefilter_disposition(&talk, mine.feelings,
            now->playerStats.mDrawState == MWMechanics::DrawState::Weapon, now->speakerStats.mEffects.mCharm, &k_settings, true);
    }

    // The words of a text, and a result's variables.
    int shortNow(void*, int i) { return mine.locals.mShorts.at(i); }
    int longNow(void*, int i) { return mine.locals.mLongs.at(i); }
    float floatNow(void*, int i) { return mine.locals.mFloats.at(i); }
    void setShort(void*, int i, int v) { mine.locals.mShorts.at(i) = static_cast<short>(v); }
    void setLong(void*, int i, int v) { mine.locals.mLongs.at(i) = v; }
    void setFloat(void*, int i, float v) { mine.locals.mFloats.at(i) = v; }
    int globalInt(void*, const char* name) { return static_cast<int>(mine.globals[lower(name)]); }
    float globalFloat(void*, const char* name) { return mine.globals[lower(name)]; }
    void setGlobalInt(void*, const char* name, int v) { mine.globals[lower(name)] = static_cast<float>(v); }
    void setGlobalFloat(void*, const char* name, float v) { mine.globals[lower(name)] = v; }
    char globalType(void*, const char* name)
    {
        return MWBase::Environment::get().getWorld()->getGlobalVariableType(name);
    }
    void show(void*, const char* message, const char* const*, int) { mine.shown.push_back(message); }
    void complain(void*, const char*) {}
    void binding(void*, const char*, char* out, size_t size) { std::snprintf(out, size, "None"); }
    template <int N>
    const char* word(void*)
    {
        static const char* const words[] = { "The Speaker", "Their Race", "Their Class", "Their Faction", "Their Rank",
            "The Player", "Your Race", "Your Class", "Your Rank", "Next Rank", "Here" };
        return words[N];
    }

    ScriptContext context()
    {
        ScriptContext c{};
        c.get_local_short = shortNow;
        c.get_local_long = longNow;
        c.get_local_float = floatNow;
        c.set_local_short = setShort;
        c.set_local_long = setLong;
        c.set_local_float = setFloat;
        c.message_box = show;
        c.report = complain;
        c.get_global_short = c.get_global_long = globalInt;
        c.get_global_float = globalFloat;
        c.set_global_short = c.set_global_long = setGlobalInt;
        c.set_global_float = setGlobalFloat;
        c.global_count = [](void*) { return 0; };
        c.global_name = [](void*, int) { return ""; };
        c.get_global_type = globalType;
        c.get_action_binding = binding;
        c.get_actor_name = word<0>;
        c.get_npc_race = word<1>;
        c.get_npc_class = word<2>;
        c.get_npc_faction = word<3>;
        c.get_npc_rank = word<4>;
        c.get_pc_name = word<5>;
        c.get_pc_race = word<6>;
        c.get_pc_class = word<7>;
        c.get_pc_rank = word<8>;
        c.get_pc_next_rank = word<9>;
        c.get_pc_bounty = [](void*) { return 0; };
        c.get_current_cell_name = word<10>;
        c.member = [](void*, const char*, const char*, char, bool, char*, size_t) -> void* {
            static int32_t nothing;
            nothing = 0;
            return &nothing;
        };
        return c;
    }

    // A compiled result, turned round for this machine.
    void runProgram(const uint8_t* file, size_t size)
    {
        const auto be32 = [&](size_t at) { return uint32_t(file[at]) << 24 | file[at + 1] << 16 | file[at + 2] << 8 | file[at + 3]; };
        if (size < 48 || std::memcmp(file, "GSCR", 4) != 0)
        {
            std::printf("  a result that isn't one\n");
            return;
        }
        const uint32_t codes = be32(8), ints = be32(12), floats = be32(16), strings = be32(20);
        std::vector<uint32_t> words;
        for (uint32_t i = 0; i < codes + ints + floats; i++)
            words.push_back(be32(48 + 4 * i));
        const size_t table = 48 + 4 * words.size();
        std::vector<const char*> texts;
        for (uint32_t i = 0; i < strings; i++)
            texts.push_back(reinterpret_cast<const char*>(file) + table + 4 * strings + be32(table + 4 * i));
        const ScriptProgram program = { words.data(), codes, reinterpret_cast<const int32_t*>(&words[codes]), ints,
            reinterpret_cast<const float*>(&words[codes + ints]), floats, texts.data(), strings };
        ScriptContext c = context();
        char error[128];
        scriptvm_run(&program, &c, error, sizeof error); // stopped by an error, OpenMW's is too
    }

    uint64_t hashOf(int topic) { return pack_hash(dialoguefile_title(&guar.file, topic)); }

    // What the journal shows again later. OpenMW keeps each text as it was
    // filled in; so does this, where the game fills it in again.
    std::map<const char*, std::string> written;
    std::map<std::pair<uint32_t, uint32_t>, std::pair<std::string, std::string>> told;

    std::string filledIn(const char* text)
    {
        static char out[8192];
        ScriptContext c = context();
        scriptfmt_defines(&c, text, true, out, sizeof out);
        return out;
    }

    const TalkHost k_host = {
        nullptr,
        [](void*) {
            const bool talked = mine.speaker.talked_to;
            dialref::toGuar(*now, mine.player, mine.speaker);
            mine.speaker.talked_to = talked;
            mine.speaker.disposition = feels();
        },
        [](void*, const DialogueLine* line, DialogueAnswer* out) {
            const uint32_t script = scriptlocals_hash(now->speaker.mNpc.mBase->mScript.getRefIdString().c_str());
            return dialoguefile_answer(&guar.answers[line->answer], line->answer_size, script, out);
        },
        [](void*, const char* title, const char* text) {
            static char out[8192];
            ScriptContext c = context();
            scriptfmt_defines(&c, text, true, out, sizeof out);
            mine.said.push_back({ title ? title : "", out });
        },
        [](void*, const DialogueAnswer* answer) {
            if (answer->program)
                runProgram(static_cast<const uint8_t*>(answer->program), answer->program_size);
        },
        [](void*) { mine.talked = true; },
        [](void*, int topic) { return journal_knows(hashOf(topic)); },
        [](void*, int topic) { journal_learn(hashOf(topic)); },
        [](void*, int topic, const DialogueLine* line) {
            const std::string& who = now->speaker.mCellRef.mRefId.getRefIdString();
            const int before = journal_heard_count();
            journal_heard(hashOf(topic), line->id, pack_hash(who.c_str()), who.c_str());
            DialogueAnswer answer;
            if (journal_heard_count() > before
                && dialoguefile_answer(&guar.answers[line->answer], line->answer_size, 0, &answer))
                told[{ static_cast<uint32_t>(hashOf(topic) >> 32), line->id }] = { who, filledIn(answer.text) };
        },
        [](void*, const char* name) { return name; },
    };
    const JournalDay k_today = { 5, 7, 20 };
}

// ---- what scripttalk.c reaches for ------------------------------------------

extern "C" {
bool scriptops_implicit(ScriptRuntime*, ScriptTarget* out, bool)
{
    *out = ScriptTarget{};
    out->has_ref = out->actor = true;
    return true;
}
bool scriptops_explicit(ScriptRuntime* rt, ScriptTarget* out, bool required)
{
    *out = ScriptTarget{};
    scriptops_pop_string(rt);
    if (required)
        scriptvm_fail(rt, "nobody of that name here");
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
void scriptops_report(ScriptRuntime*, const char*) {}
const WorldChange* worldstate_find(WorldRef)
{
    return nullptr;
}
void log_message(LogLevel, const char*, const char* format, ...)
{
    std::printf("  log: %s\n", format);
}
int talkers_disposition(const ScriptTarget*)
{
    return game.isNpc[0] && !(guar.of.record->flags & SPEAKER_NPC) ? 0 : feels();
}
int talkers_own_feelings(const ScriptTarget*)
{
    return mine.feelings;
}
bool talkers_set_feelings(const ScriptTarget*, int disposition)
{
    if (guar.of.record->flags & SPEAKER_NPC)
        mine.feelings = disposition;
    return true;
}
void talking_to(const ScriptTarget*)
{
    mine.shown.push_back("(greets)");
}
bool talking_add_topic(const char* id)
{
    const int topic = dialoguefile_topic(&guar.file, id);
    return topic >= 0 && journal_learn(hashOf(topic));
}
bool talking_journal(const char* quest, int index, const ScriptTarget*)
{
    const int q = journal_quest(quest), before = journal_written();
    if (q >= 0 && journal_add(q, index, k_today, pack_hash(now->speaker.mCellRef.mRefId.getRefIdString().c_str())))
        mine.shown.push_back("#{sJournalEntry}");
    if (journal_written() > before)
    {
        const JournalEntry e = journal_entry(before);
        written[e.text] = filledIn(e.text);
    }
    return q >= 0;
}
void talking_add_choice(const char* text, int value)
{
    talk_add_choice(&mine.talk, text, value);
}
void talking_say_goodbye(void)
{
    talk_goodbye(&mine.talk);
}
void talking_clear_info(const ScriptTarget*)
{
    if (mine.talk.last_topic >= 0)
        journal_unheard(hashOf(mine.talk.last_topic), now->speaker.mCellRef.mRefId.getRefIdString().c_str());
}
}

namespace
{
    // ---- comparing ---------------------------------------------------------

    struct Watch
    {
        long steps = 0, said = 0, choices = 0, different = 0, topics = 0;
        std::set<std::string> heard;

        bool same(bool ok, const char* what, const std::string& theirs, const std::string& ours)
        {
            if (!ok && different++ < 12)
                std::printf("  %s, %s: OpenMW \"%.150s\", Guar \"%.150s\"\n",
                    now->speaker.mCellRef.mRefId.getRefIdString().c_str(), what, theirs.c_str(), ours.c_str());
            return ok;
        }
        bool same(const std::string& theirs, const std::string& ours, const char* what)
        {
            return same(theirs == ours, what, theirs, ours);
        }
        bool same(long theirs, long ours, const char* what)
        {
            return same(theirs == ours, what, std::to_string(theirs), std::to_string(ours));
        }
    };

    std::string join(const std::vector<std::string>& all)
    {
        std::string text;
        for (const std::string& one : all)
            text += one + "|";
        return text;
    }

    std::string join(const Said& all)
    {
        std::string text;
        for (const auto& [title, said] : all)
            text += "[" + title + "] " + said + "|";
        return text;
    }

    // After each step: what was said and shown, what can be asked and answered.
    bool compareStep(Watch& w, MWDialogue::DialogueManager& theirs, Callback& callback, std::vector<int>& topics)
    {
        w.steps++;
        w.said += static_cast<long>(callback.said.size());
        for (const auto& [title, text] : callback.said)
            w.heard.insert(text);
        bool ok = w.same(join(callback.said), join(mine.said), "said");
        ok &= w.same(join(now->shown), join(mine.shown), "shown");
        std::vector<std::string> offered, ours;
        for (const auto& [text, value] : theirs.getChoices())
            offered.push_back(text + "=" + std::to_string(value));
        for (int i = 0; i < mine.talk.choice_count; i++)
            ours.push_back(std::string(mine.talk.choices[i].text) + "=" + std::to_string(mine.talk.choices[i].value));
        w.choices += static_cast<long>(offered.size());
        ok &= w.same(join(offered), join(ours), "choices");
        ok &= w.same(theirs.isInChoice(), mine.talk.in_choice, "wants an answer");
        ok &= w.same(theirs.isGoodbye(), mine.talk.goodbye, "goodbye");
        std::vector<uint8_t> bits(TALK_TOPICS / 8);
        const int count = talk_topics(&mine.talk, bits.data());
        std::vector<std::string> asks;
        for (const std::string& t : theirs.getAvailableTopics())
            asks.push_back(lower(t));
        ours.clear();
        topics.clear();
        for (int i = 0; i < guar.file.topic_count; i++)
            if (bits[i / 8] >> (i % 8) & 1)
            {
                topics.push_back(i);
                ours.push_back(lower(dialoguefile_title(&guar.file, i)));
            }
        w.topics += static_cast<long>(asks.size());
        ok &= w.same(count, static_cast<long>(ours.size()), "how many topics");
        std::sort(asks.begin(), asks.end());
        std::sort(ours.begin(), ours.end());
        ok &= w.same(join(asks), join(ours), "topics");
        callback.said.clear();
        mine.said.clear();
        now->shown.clear();
        mine.shown.clear();
        return ok;
    }

    std::vector<uint32_t> journalWords()
    {
        std::vector<uint8_t> blob(journal_write(nullptr, 0));
        journal_write(blob.data(), blob.size());
        std::vector<uint32_t> words;
        for (size_t i = 0; i + 4 <= blob.size(); i += 4)
            words.push_back(uint32_t(blob[i]) << 24 | blob[i + 1] << 16 | blob[i + 2] << 8 | blob[i + 3]);
        return words;
    }

    // After a talk: everything it changed.
    void compareAll(Watch& w, const MWDialogue::Journal& theirs, const MWDialogue::DialogueManager& manager)
    {
        w.same(now->speakerStats.mBaseDisposition, mine.feelings, "feels");
        w.same(now->speakerStats.mTalked, mine.talked, "has talked");
        for (const auto& [name, type] : game.globals)
            w.same(static_cast<long>(now->globals[name] * 8), static_cast<long>(mine.globals[name] * 8), name.c_str());
        const MWScript::Locals& locals = now->speaker.mRefData.mLocals;
        w.same(locals.mShorts == mine.locals.mShorts && locals.mLongs == mine.locals.mLongs
                && locals.mFloats == mine.locals.mFloats,
            "its script's variables", "", "");
        for (const auto& [id, d] : game.dialogues)
        {
            if (d.mType != ESM::Dialogue::Journal)
                continue;
            const int quest = journal_quest(id.getRefIdString().c_str());
            w.same(quest >= 0, "a quest", id.getRefIdString(), "none");
            w.same(theirs.getJournalIndex(id), journal_index(quest), "how far a quest is");
            auto it = theirs.getQuests().find(id);
            w.same(it != theirs.getQuests().end() && it->second.isFinished(), journal_finished(quest), "a quest finished");
        }
        // What's saved: the entries in order, the topics, what was heard.
        const std::vector<uint32_t> words = journalWords();
        const uint32_t started = words[2], written = words[3], known = words[4], heard = words[5];
        const uint32_t* at = &words[6] + 3 * started;
        const auto hash = [](const ESM::RefId& id) { return scriptlocals_hash(id.getRefIdString().c_str()); };
        w.same(static_cast<long>(theirs.getQuests().size()), started, "quests begun");
        if (w.same(static_cast<long>(theirs.getEntries().size()), written, "entries written"))
            for (const MWDialogue::StampedJournalEntry& e : theirs.getEntries())
            {
                w.same(hash(e.mTopic) == at[0] && hash(e.mInfoId) == at[1] && e.mDay == static_cast<int>(at[2])
                        && e.mMonth == static_cast<int>(at[3] >> 24) && e.mDayOfMonth == static_cast<int>(at[3] >> 16 & 0xFF),
                    "an entry", e.mTopic.getRefIdString(), "another");
                at += 5;
            }
        else
            at += 5 * written;
        at += 2 * known;
        long total = 0;
        for (const auto& [id, topic] : theirs.getTopics())
        {
            // Guar has them all in one list: this topic's, in order.
            const uint32_t which = static_cast<uint32_t>(pack_hash(id.getRefIdString().c_str()) >> 32);
            uint32_t i = 0;
            for (const MWDialogue::Entry& e : topic)
            {
                while (i < heard && at[4 * i] != which)
                    i++;
                const uint32_t who = static_cast<uint32_t>(pack_hash(e.mActorName.c_str()) >> 32);
                w.same(i < heard && at[4 * i + 1] == hash(e.mInfoId) && at[4 * i + 2] == who, "something heard",
                    id.getRefIdString(), "not");
                i++;
                total++;
            }
        }
        w.same(total, heard, "how much was heard");
        (void)manager;
    }
}

// ---- what the journal's window shows ---------------------------------------

namespace
{
    const JournalBookHost k_book = {
        nullptr,
        &guar.file,
        [](void*, const char* name, const char*) { return name; },
        [](void*, const JournalEntry* e) { return written[e->text].c_str(); },
        [](void*, int topic, const JournalHeard* h, const char** who, const char** text) {
            const auto it = told.find({ static_cast<uint32_t>(hashOf(topic) >> 32), h->line });
            if (it == told.end())
                return false;
            *who = it->second.first.c_str();
            *text = it->second.second.c_str();
            return true;
        },
    };

    // A section as one line: its heading, its text, and the topics named in it.
    std::vector<std::string> ourSections(JournalBookKind kind, int about, const std::vector<uint8_t>& topics)
    {
        static JournalBook book;
        static char room[16384];
        journalbook_open(&book, kind, about, &guar.file);
        std::vector<std::string> all;
        for (int i = 0; i < journalbook_sections(&book); i++)
        {
            BookSection s;
            size_t words;
            journalbook_section(&book, &k_book, i, room, sizeof room, &s, &words);
            std::string line = std::string(s.heading) + "|" + s.text + "|";
            static TopicLink links[TALK_LINKS];
            const int n = topiclinks_find(&guar.file, topics.data(), s.text + words, links, TALK_LINKS);
            for (int k = 0; k < n; k++)
                line += std::to_string(words + links[k].shown_start) + "-" + std::to_string(words + links[k].shown_end) + " "
                    + lower(dialoguefile_title(&guar.file, links[k].topic)) + ";";
            all.push_back(line);
        }
        return all;
    }

    std::string named(const MWGui::JournalViewModel::Entry& e, size_t before)
    {
        std::string links;
        e.visitSpans([&](const MWDialogue::Topic* topic, size_t begin, size_t end) {
            if (topic)
                links += std::to_string(before + begin) + "-" + std::to_string(before + end) + " "
                    + lower(std::string(topic->getName())) + ";";
        });
        return links;
    }

    long s_shown = 0;

    void compareLines(Watch& w, const std::vector<std::string>& theirs, const std::vector<std::string>& ours, const char* what)
    {
        w.same(static_cast<long>(theirs.size()), static_cast<long>(ours.size()), what);
        for (size_t i = 0; i < theirs.size() && i < ours.size(); i++)
            w.same(theirs[i], ours[i], what);
        s_shown += static_cast<long>(theirs.size());
    }

    // JournalBooks::createJournalBook, createQuestBook and createTopicBook
    // write these sections; JournalWindowImpl lists these names.
    void compareJournal(Watch& w, const MWDialogue::Journal& theirs)
    {
        const std::shared_ptr<MWGui::JournalViewModel> model = MWGui::JournalViewModel::create();
        model->load();
        std::vector<uint8_t> topics(guar.file.topic_count / 8 + 1);
        journalbook_topics(&guar.file, topics.data());

        std::vector<std::string> sections;
        const auto entries = [&](std::string_view quest) {
            sections.clear();
            if (!quest.empty())
                sections.push_back(std::string(quest) + "||");
            model->visitJournalEntries(quest, [&](const MWGui::JournalViewModel::JournalEntry& e) {
                sections.push_back((quest.empty() ? std::string(e.timestamp()) : "") + "|" + std::string(e.body()) + "|"
                    + named(e, 0));
            });
        };
        w.same(model->isEmpty(), journal_written() == 0, "an empty journal");
        if (!model->isEmpty())
        {
            entries("");
            compareLines(w, sections, ourSections(JOURNALBOOK_ALL, 0, topics), "the journal");
        }

        for (const bool running : { true, false })
        {
            std::vector<std::pair<std::string, bool>> quests;
            model->visitQuestNames(running, [&](std::string_view name, bool over) { quests.push_back({ std::string(name), over }); });
            std::sort(quests.begin(), quests.end(),
                [](const auto& a, const auto& b) { return Misc::StringUtils::ciLess(a.first, b.first); });
            static uint16_t ours[4096];
            const int count = journalbook_quests(running, ours, 4096);
            if (!w.same(static_cast<long>(quests.size()), count, "quests listed"))
                continue;
            for (int i = 0; i < count; i++)
            {
                w.same(quests[i].first, journal_name(ours[i]), "a quest's name");
                w.same(quests[i].second, journalbook_quest_over(ours[i]), "a quest that's over");
                entries(quests[i].first);
                compareLines(w, sections, ourSections(JOURNALBOOK_QUEST, ours[i], topics), "a quest's entries");
            }
        }

        for (char letter = 'A'; letter <= 'Z'; letter++)
        {
            std::vector<std::string> names, mineNames;
            model->visitTopicNamesStartingWith(letter, [&](std::string_view name) { names.push_back(std::string(name)); });
            static uint16_t ours[4096];
            const int count = journalbook_topics_with(&guar.file, topics.data(), letter, ours, 4096);
            for (int i = 0; i < count; i++)
                mineNames.push_back(dialoguefile_title(&guar.file, ours[i]));
            compareLines(w, names, mineNames, "topics by their letter");
        }
        for (const auto& [id, topic] : theirs.getTopics())
        {
            sections.clear();
            model->visitTopicName(topic, [&](std::string_view name) { sections.push_back(std::string(name) + "||"); });
            model->visitTopicEntries(topic, [&](const MWGui::JournalViewModel::TopicEntry& e) {
                const std::string who = std::string(e.source()) + ", \"";
                sections.push_back("|" + who + std::string(e.body()) + "\"|" + named(e, who.size()));
            });
            compareLines(w, sections, ourSections(JOURNALBOOK_TOPIC, dialoguefile_topic(&guar.file, id.getRefIdString().c_str()), topics),
                "a topic's answers");
        }
        model->unload();
    }
}

namespace dialref
{
    int compareTalks(int talks)
    {
        std::vector<size_t> named, everyone;
        for (size_t i = 0; i < game.speakers.size(); i++)
        {
            if (game.lines.count(lower(game.speakers[i].mId.getRefIdString())))
                named.push_back(i);
            if (game.lines.count(lower(game.speakers[i].mId.getRefIdString())) || game.isNpc[i])
                everyone.push_back(i);
        }
        std::vector<int> quests;
        std::vector<std::pair<const ESM::Dialogue*, int>> indexes;
        for (const auto& [id, d] : game.dialogues)
            for (const ESM::DialInfo& info : d.mInfo)
                if (d.mType == ESM::Dialogue::Journal)
                    indexes.push_back({ &d, info.mData.mJournalIndex });

        std::ifstream in(guar.quests, std::ios::binary);
        std::vector<uint64_t> file(1);
        const std::string bytes{ std::istreambuf_iterator<char>(in), {} };
        file.resize(bytes.size() / 8 + 1);
        std::memcpy(file.data(), bytes.data(), bytes.size());
        std::vector<uint64_t> memory(journal_memory_size(file.data(), bytes.size()) / 8 + 1);
        if (!journal_init(memory.data(), memory.size() * 8, file.data(), bytes.size()))
        {
            std::printf("dialref: Guar can't read %s\n", guar.quests.c_str());
            return 1;
        }
        scriptvm_clear();
        scripttalk_init();

        Compiler::Extensions extensions;
        Compiler::registerExtensions(extensions);
        Translation::Storage translations;
        std::unique_ptr<MWDialogue::DialogueManager> manager;
        MWDialogue::Journal journal;
        MWBase::Environment::get().mJournal = &journal;

        Watch w;
        std::vector<size_t> cast; // those met in this game, again and again
        for (int n = 0; n < talks && w.different < 200; n++)
        {
            if (n % 40 == 0) // another game
            {
                cast.clear();
                for (int i = roll(1, 8); i > 0; i--)
                {
                    const std::vector<size_t>& from = chance(85) && !named.empty() ? named : everyone;
                    cast.push_back(from[roll(0, static_cast<int>(from.size()) - 1)]);
                }
                manager = std::make_unique<MWDialogue::DialogueManager>(extensions, translations);
                MWBase::Environment::get().mDialogue = manager.get();
                journal.clear();
                journal_clear();
                written.clear();
                told.clear();
                for (int i = roll(0, 12); i > 0 && !indexes.empty(); i--)
                {
                    const auto& [quest, index] = indexes[roll(0, static_cast<int>(indexes.size()) - 1)];
                    journal.setJournalIndex(quest->mId, index);
                    journal_set_index(journal_quest(quest->mId.getRefIdString().c_str()), index);
                }
                for (int i = 0; i < guar.file.topic_count; i++)
                    if (chance(20))
                    {
                        manager->addTopic(ESM::RefId::stringRefId(dialoguefile_title(&guar.file, i)));
                        journal_learn(hashOf(i));
                    }
            }
            static State s;
            const size_t who = cast[roll(0, static_cast<int>(cast.size()) - 1)];
            makeUp(s, who);
            if (!openSpeaker(game.speakers[who].mId.getRefIdString()))
                return 1;
            s.speaker.mRefData.mLocals.mEmpty = false;
            s.reactions.clear(); // the factions feel as they do at the start
            for (const auto& [name, type] : game.globals)
                s.globals[name] = static_cast<float>(valueOf(ESM::DialogueCondition::Function_Global, name));
            s.globals["dayspassed"] = static_cast<float>(k_today.passed);
            s.globals["month"] = static_cast<float>(k_today.month);
            s.globals["day"] = static_cast<float>(k_today.day);
            s.speakerStats.mTalked = s.talkedTo;
            s.talk = true;
            mine.globals.clear();
            for (const auto& [name, type] : game.globals)
                mine.globals[name] = s.globals[name];
            mine.locals = s.speaker.mRefData.mLocals;
            mine.feelings = s.speakerStats.mBaseDisposition;
            mine.talked = s.talkedTo;
            mine.said.clear();
            mine.shown.clear();
            toGuar(s, mine.player, mine.speaker);

            const MWWorld::Ptr speaker(&s.speaker);
            Callback callback;
            // What other scripts did to the journal in between.
            for (int i = indexes.empty() ? 0 : roll(0, 4); i > 0; i--)
            {
                const auto& [quest, index] = indexes[roll(0, static_cast<int>(indexes.size()) - 1)];
                const int at = chance(85) ? index : roll(-1, 100);
                const std::string id = quest->mId.getRefIdString(), rest = " \"" + id + "\" " + std::to_string(at);
                const bool sets = chance(15);
                manager->executeScript((sets ? "SetJournalIndex" : "Journal") + rest, speaker);
                if (sets)
                    journal_set_index(journal_quest(id.c_str()), at);
                else
                    talking_journal(id.c_str(), at, nullptr);
            }
            w.same(join(s.shown), join(mine.shown), "told of the journal");
            s.shown.clear();
            mine.shown.clear();
            const DialogueTalk talk = { &guar.file, &guar.of, &mine.player, &mine.speaker, &k_world, -1 };
            const bool begins = manager->startDialogue(speaker, &callback);
            std::vector<int> topics;
            bool ok = w.same(begins, talk_start(&mine.talk, &k_host, &talk), "a greeting");
            ok = ok && (!begins || compareStep(w, *manager, callback, topics));
            for (int step = roll(1, 12); ok && begins && step > 0 && !mine.talk.goodbye; step--)
            {
                if (mine.talk.choice_count && !chance(5))
                {
                    const int value = chance(95) ? mine.talk.choices[roll(0, mine.talk.choice_count - 1)].value : roll(-1, 9);
                    manager->questionAnswered(value, &callback);
                    talk_choose(&mine.talk, value);
                }
                else
                {
                    // One of those there are, or anything: a choice is waited for.
                    const int topic = !topics.empty() && chance(90) ? topics[roll(0, static_cast<int>(topics.size()) - 1)]
                                                                     : roll(0, guar.file.topic_count - 1);
                    manager->keywordSelected(dialoguefile_title(&guar.file, topic), &callback);
                    talk_ask(&mine.talk, topic);
                }
                ok = compareStep(w, *manager, callback, topics);
                if (chance(10))
                {
                    manager->clearInfoActor(speaker);
                    talking_clear_info(nullptr);
                }
            }
            if (begins)
                manager->goodbyeSelected();
            compareAll(w, journal, *manager);
            if (n % 5 == 4)
                compareJournal(w, journal);
        }
        std::printf("dialref: %d whole talks of %ld steps: %ld things said, %zu different; %ld choices, %ld topics "
                    "offered; %ld differ\n",
            talks, w.steps, w.said, w.heard.size(), w.choices, w.topics, w.different);
        std::printf("dialref: %ld lines of the journal's window compared among them\n", s_shown);
        return w.different != 0;
    }
}

// The C interpreter (source/script/scriptvm.c) against OpenMW's own
// (third_party/openmw/components/interpreter): every script is compiled by
// OpenMW's compiler, then run by both on the same made-up world, which
// records what each did (locals, globals, other scripts' variables,
// message boxes and reports, and whether it stopped with an error). The two
// records must match. The scripts are this file's own, made to reach every
// opcode and every way of formatting a message, and the 43 in OpenMW's
// tests (openmw/testscripts.cpp, read at run time).

#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <components/compiler/context.hpp>
#include <components/compiler/exception.hpp>
#include <components/compiler/extensions.hpp>
#include <components/compiler/extensions0.hpp>
#include <components/compiler/fileparser.hpp>
#include <components/compiler/opcodes.hpp>
#include <components/compiler/scanner.hpp>
#include <components/compiler/streamerrorhandler.hpp>
#include <components/interpreter/context.hpp>
#include <components/interpreter/installopcodes.hpp>
#include <components/interpreter/interpreter.hpp>
#include <components/interpreter/opcodes.hpp>
#include <components/interpreter/runtime.hpp>
#include <components/debug/debuglog.hpp>
#include <components/misc/strings/lower.hpp>

extern "C"
{
#include "script/scriptvm.h"
}

#include "script/opcodes.h"

// The game functions' opcodes (script/scriptops.c) are OpenMW's compiler's.
static_assert(OP_ADD_ITEM == Compiler::Container::opcodeAddItem);
static_assert(OP_ADD_ITEM_EXPLICIT == Compiler::Container::opcodeAddItemExplicit);
static_assert(OP_GET_ITEM_COUNT == Compiler::Container::opcodeGetItemCount);
static_assert(OP_GET_ITEM_COUNT_EXPLICIT == Compiler::Container::opcodeGetItemCountExplicit);
static_assert(OP_REMOVE_ITEM == Compiler::Container::opcodeRemoveItem);
static_assert(OP_REMOVE_ITEM_EXPLICIT == Compiler::Container::opcodeRemoveItemExplicit);
static_assert(OP_CELL_CHANGED == Compiler::Cell::opcodeCellChanged);
static_assert(OP_GET_INTERIOR == Compiler::Cell::opcodeGetInterior);
static_assert(OP_GET_PC_CELL == Compiler::Cell::opcodeGetPCCell);
static_assert(OP_COC == Compiler::Cell::opcodeCOC);
static_assert(OP_COE == Compiler::Cell::opcodeCOE);
static_assert(OP_TOGGLE_COLLISION == Compiler::Control::opcodeToggleCollision);
static_assert(OP_GET_JOURNAL_INDEX == Compiler::Dialogue::opcodeGetJournalIndex);
static_assert(OP_GET_BUTTON_PRESSED == Compiler::Gui::opcodeGetButtonPressed);
static_assert(OP_ON_ACTIVATE == Compiler::Misc::opcodeOnActivate);
static_assert(OP_ON_ACTIVATE_EXPLICIT == Compiler::Misc::opcodeOnActivateExplicit);
static_assert(OP_MENU_MODE == Compiler::Misc::opcodeMenuMode);
static_assert(OP_RANDOM == Compiler::Misc::opcodeRandom);
static_assert(OP_SCRIPT_RUNNING == Compiler::Misc::opcodeScriptRunning);
static_assert(OP_START_SCRIPT == Compiler::Misc::opcodeStartScript);
static_assert(OP_STOP_SCRIPT == Compiler::Misc::opcodeStopScript);
static_assert(OP_GET_SECONDS_PASSED == Compiler::Misc::opcodeGetSecondsPassed);
static_assert(OP_ENABLE == Compiler::Misc::opcodeEnable);
static_assert(OP_DISABLE == Compiler::Misc::opcodeDisable);
static_assert(OP_GET_DISABLED == Compiler::Misc::opcodeGetDisabled);
static_assert(OP_ENABLE_EXPLICIT == Compiler::Misc::opcodeEnableExplicit);
static_assert(OP_DISABLE_EXPLICIT == Compiler::Misc::opcodeDisableExplicit);
static_assert(OP_GET_DISABLED_EXPLICIT == Compiler::Misc::opcodeGetDisabledExplicit);
static_assert(OP_START_SCRIPT_EXPLICIT == Compiler::Misc::opcodeStartScriptExplicit);
static_assert(OP_GET_POS == Compiler::Transformation::opcodeGetPos);
static_assert(OP_GET_POS_EXPLICIT == Compiler::Transformation::opcodeGetPosExplicit);
static_assert(OP_GET_ANGLE == Compiler::Transformation::opcodeGetAngle);
static_assert(OP_GET_ANGLE_EXPLICIT == Compiler::Transformation::opcodeGetAngleExplicit);
static_assert(OP_GET_STARTING_POS == Compiler::Transformation::opcodeGetStartingPos);
static_assert(OP_GET_STARTING_POS_EXPLICIT == Compiler::Transformation::opcodeGetStartingPosExplicit);
static_assert(OP_GET_STARTING_ANGLE == Compiler::Transformation::opcodeGetStartingAngle);
static_assert(
    OP_GET_STARTING_ANGLE_EXPLICIT == Compiler::Transformation::opcodeGetStartingAngleExplicit);
static_assert(OP_SET_SCALE == Compiler::Transformation::opcodeSetScale);
static_assert(OP_SET_SCALE_EXPLICIT == Compiler::Transformation::opcodeSetScaleExplicit);
static_assert(OP_SET_ANGLE == Compiler::Transformation::opcodeSetAngle);
static_assert(OP_SET_ANGLE_EXPLICIT == Compiler::Transformation::opcodeSetAngleExplicit);
static_assert(OP_GET_SCALE == Compiler::Transformation::opcodeGetScale);
static_assert(OP_GET_SCALE_EXPLICIT == Compiler::Transformation::opcodeGetScaleExplicit);
static_assert(OP_SET_POS == Compiler::Transformation::opcodeSetPos);
static_assert(OP_SET_POS_EXPLICIT == Compiler::Transformation::opcodeSetPosExplicit);
static_assert(OP_POSITION == Compiler::Transformation::opcodePosition);
static_assert(OP_POSITION_EXPLICIT == Compiler::Transformation::opcodePositionExplicit);
static_assert(OP_POSITION_CELL == Compiler::Transformation::opcodePositionCell);
static_assert(OP_POSITION_CELL_EXPLICIT == Compiler::Transformation::opcodePositionCellExplicit);
static_assert(OP_MOD_SCALE == Compiler::Transformation::opcodeModScale);
static_assert(OP_MOD_SCALE_EXPLICIT == Compiler::Transformation::opcodeModScaleExplicit);
static_assert(OP_ROTATE == Compiler::Transformation::opcodeRotate);
static_assert(OP_ROTATE_EXPLICIT == Compiler::Transformation::opcodeRotateExplicit);
static_assert(OP_SET_AT_START == Compiler::Transformation::opcodeSetAtStart);
static_assert(OP_SET_AT_START_EXPLICIT == Compiler::Transformation::opcodeSetAtStartExplicit);
static_assert(OP_MOVE == Compiler::Transformation::opcodeMove);
static_assert(OP_MOVE_EXPLICIT == Compiler::Transformation::opcodeMoveExplicit);
static_assert(OP_MOVE_WORLD == Compiler::Transformation::opcodeMoveWorld);
static_assert(OP_MOVE_WORLD_EXPLICIT == Compiler::Transformation::opcodeMoveWorldExplicit);
static_assert(OP_GET_DISTANCE == Compiler::Transformation::opcodeGetDistance);
static_assert(OP_GET_DISTANCE_EXPLICIT == Compiler::Transformation::opcodeGetDistanceExplicit);
static_assert(OP3_AI_TRAVEL == Compiler::Ai::opcodeAiTravel);
static_assert(OP3_AI_TRAVEL_EXPLICIT == Compiler::Ai::opcodeAiTravelExplicit);
static_assert(OP3_AI_ESCORT == Compiler::Ai::opcodeAiEscort);
static_assert(OP3_AI_ESCORT_EXPLICIT == Compiler::Ai::opcodeAiEscortExplicit);
static_assert(OP3_AI_WANDER == Compiler::Ai::opcodeAiWander);
static_assert(OP3_AI_WANDER_EXPLICIT == Compiler::Ai::opcodeAiWanderExplicit);
static_assert(OP3_AI_ESCORT_CELL == Compiler::Ai::opcodeAiEscortCell);
static_assert(OP3_AI_ESCORT_CELL_EXPLICIT == Compiler::Ai::opcodeAiEscortCellExplicit);
static_assert(OP3_AI_FOLLOW == Compiler::Ai::opcodeAiFollow);
static_assert(OP3_AI_FOLLOW_EXPLICIT == Compiler::Ai::opcodeAiFollowExplicit);
static_assert(OP3_AI_FOLLOW_CELL == Compiler::Ai::opcodeAiFollowCell);
static_assert(OP3_AI_FOLLOW_CELL_EXPLICIT == Compiler::Ai::opcodeAiFollowCellExplicit);
static_assert(OP_GET_AI_PACKAGE_DONE == Compiler::Ai::opcodeGetAiPackageDone);
static_assert(OP_GET_AI_PACKAGE_DONE_EXPLICIT == Compiler::Ai::opcodeGetAiPackageDoneExplicit);
static_assert(OP_GET_CURRENT_AI_PACKAGE == Compiler::Ai::opcodeGetCurrentAiPackage);
static_assert(OP_GET_CURRENT_AI_PACKAGE_EXPLICIT == Compiler::Ai::opcodeGetCurrentAiPackageExplicit);

namespace
{
    using Misc::StringUtils::lowerCase;

    int s_failures = 0;

    // ---- the made-up world ------------------------------------------------

    struct Global
    {
        char type;
        int i = 0;
        float f = 0.0f;
    };

    // Another script's variable, as OpenMW's Locals keep them.
    struct Member
    {
        char type;
        int16_t s = 0;
        int32_t l = 0;
        float f = 0.0f;
    };

    // What a run did, in a form both interpreters fill the same way.
    struct World
    {
        std::vector<int> shorts = std::vector<int>(8), longs = std::vector<int>(8);
        std::vector<float> floats = std::vector<float>(8);
        std::map<std::string, Global> globals;
        std::map<std::string, Member> members; // "id.name", once asked for
        std::vector<std::string> events; // message boxes and reports, in order
        bool failed = false;

        World()
        {
            globals["gshort"] = { 's', 7, 0 };
            globals["glong"] = { 'l', 100000, 0 };
            globals["gfloat"] = { 'f', 0, 2.5f };
            globals["gshortlonger"] = { 's', 9, 0 };
        }

        // OpenMW's Locals keep shorts as 16 bits, and longs and floats as they are.
        void setShort(int index, int v)
        {
            if (index >= 0 && index < 8)
                shorts[index] = static_cast<int16_t>(v);
        }
        int getShort(int index) const { return index >= 0 && index < 8 ? shorts[index] : 0; }

        // Globals: OpenMW's ESM::Variant: shorts and longs as int32, floats as float.
        int getGlobalInt(std::string_view name) const
        {
            auto it = globals.find(lowerCase(name));
            if (it == globals.end())
                return 0;
            return it->second.type == 'f' ? static_cast<int>(it->second.f) : it->second.i;
        }
        float getGlobalFloat(std::string_view name) const
        {
            auto it = globals.find(lowerCase(name));
            if (it == globals.end())
                return 0;
            return it->second.type == 'f' ? it->second.f : static_cast<float>(it->second.i);
        }
        void setGlobalInt(std::string_view name, int v)
        {
            auto it = globals.find(lowerCase(name));
            if (it == globals.end())
                return;
            if (it->second.type == 'f')
                it->second.f = static_cast<float>(v);
            else
                it->second.i = v;
        }
        void setGlobalFloat(std::string_view name, float v)
        {
            auto it = globals.find(lowerCase(name));
            if (it == globals.end())
                return;
            if (it->second.type == 'f')
                it->second.f = v;
            else
                it->second.i = static_cast<int>(v);
        }
        // What it is before anything sets it says whose it is. There's no "missing" anywhere:
        // OpenMW's InterpreterContext throws then (findLocalVariableIndex).
        Member& member(std::string_view id, std::string_view name, char type, bool global)
        {
            if (lowerCase(name) == "missing")
                throw std::runtime_error("no such variable");
            const std::string key
                = lowerCase(id) + "." + lowerCase(name) + (global ? "/g" : "/r");
            auto [it, added] = members.try_emplace(key, Member{ type });
            if (added)
            {
                it->second.s = static_cast<int16_t>(3 + name.size() + (global ? 100 : 0));
                it->second.l = static_cast<int32_t>(50000 + id.size() + (global ? 100 : 0));
                it->second.f = 0.5f + (global ? 1 : 0);
            }
            return it->second;
        }
        std::string text() const
        {
            std::ostringstream out;
            for (int i = 0; i < 8; i++)
                out << shorts[i] << " " << longs[i] << " " << floats[i] << "; ";
            for (const auto& [name, g] : globals)
                out << name << "=" << g.i << "/" << g.f << " ";
            for (const auto& [key, m] : members)
                out << key << "=" << m.type << m.s << "/" << m.l << "/" << m.f << " ";
            for (const auto& e : events)
                out << "[" << e << "] ";
            out << (failed ? "FAILED" : "ok");
            return out.str();
        }
    };

    const char* textOf(std::string_view s)
    {
        static std::string keep[8];
        static int next = 0;
        keep[next] = std::string(s);
        const char* p = keep[next].c_str();
        next = (next + 1) % 8;
        return p;
    }

    // ---- OpenMW's interpreter on the world -------------------------------

    class OpenMWContext : public Interpreter::Context
    {
    public:
        World& w;

        explicit OpenMWContext(World& world)
            : w(world)
        {
        }
        ESM::RefId getTarget() const override { return {}; }
        int getLocalShort(int index) const override { return w.getShort(index); }
        int getLocalLong(int index) const override { return index >= 0 && index < 8 ? w.longs[index] : 0; }
        float getLocalFloat(int index) const override { return index >= 0 && index < 8 ? w.floats[index] : 0; }
        void setLocalShort(int index, int value) override { w.setShort(index, value); }
        void setLocalLong(int index, int value) override
        {
            if (index >= 0 && index < 8)
                w.longs[index] = value;
        }
        void setLocalFloat(int index, float value) override
        {
            if (index >= 0 && index < 8)
                w.floats[index] = value;
        }
        void messageBox(std::string_view message, const std::vector<std::string>& buttons) override
        {
            std::string e = "box:" + std::string(message);
            for (const auto& b : buttons)
                e += "|" + b;
            w.events.push_back(e);
        }
        void report(const std::string& message) override { w.events.push_back("report:" + message); }
        int getGlobalShort(std::string_view name) const override { return w.getGlobalInt(name); }
        int getGlobalLong(std::string_view name) const override { return w.getGlobalInt(name); }
        float getGlobalFloat(std::string_view name) const override { return w.getGlobalFloat(name); }
        void setGlobalShort(std::string_view name, int value) override { w.setGlobalInt(name, value); }
        void setGlobalLong(std::string_view name, int value) override { w.setGlobalInt(name, value); }
        void setGlobalFloat(std::string_view name, float value) override { w.setGlobalFloat(name, value); }
        std::vector<std::string> getGlobals() const override
        {
            std::vector<std::string> names;
            for (const auto& [name, g] : w.globals)
                names.push_back(name);
            return names;
        }
        char getGlobalType(std::string_view name) const override
        {
            auto it = w.globals.find(lowerCase(name));
            return it == w.globals.end() ? ' ' : it->second.type;
        }
        std::string getActionBinding(std::string_view action) const override
        {
            return "<" + std::string(action) + ">";
        }
        std::string_view getActorName() const override { return "Fargoth"; }
        std::string_view getNPCRace() const override { return "Wood Elf"; }
        std::string_view getNPCClass() const override { return "Commoner"; }
        std::string_view getNPCFaction() const override { return ""; }
        std::string_view getNPCRank() const override { return ""; }
        std::string_view getPCName() const override { return "Nerevar"; }
        std::string_view getPCRace() const override { return "Dark Elf"; }
        std::string_view getPCClass() const override { return "Spellsword"; }
        std::string_view getPCRank() const override { return "Hound"; }
        std::string_view getPCNextRank() const override { return "Oathman"; }
        int getPCBounty() const override { return 40; }
        std::string_view getCurrentCellName() const override { return "Seyda Neen"; }
        int getMemberShort(ESM::RefId id, std::string_view name, bool global) const override
        {
            return w.member(id.getRefIdString(), name, 's', global).s;
        }
        int getMemberLong(ESM::RefId id, std::string_view name, bool global) const override
        {
            return w.member(id.getRefIdString(), name, 'l', global).l;
        }
        float getMemberFloat(ESM::RefId id, std::string_view name, bool global) const override
        {
            return w.member(id.getRefIdString(), name, 'f', global).f;
        }
        void setMemberShort(ESM::RefId id, std::string_view name, int value, bool global) override
        {
            w.member(id.getRefIdString(), name, 's', global).s = static_cast<int16_t>(value);
        }
        void setMemberLong(ESM::RefId id, std::string_view name, int value, bool global) override
        {
            w.member(id.getRefIdString(), name, 'l', global).l = value;
        }
        void setMemberFloat(ESM::RefId id, std::string_view name, float value, bool global) override
        {
            w.member(id.getRefIdString(), name, 'f', global).f = value;
        }
    };

    // Two game opcodes, given to both interpreters: GetSecondsPassed and Random.
    class OpGetSecondsPassed : public Interpreter::Opcode0
    {
    public:
        void execute(Interpreter::Runtime& runtime) override { runtime.push(0.25f); }
    };
    class OpRandom : public Interpreter::Opcode0
    {
    public:
        void execute(Interpreter::Runtime& runtime) override
        {
            Interpreter::Type_Integer limit = runtime[0].mInteger;
            runtime.pop();
            runtime.push(static_cast<Interpreter::Type_Float>(limit / 2));
        }
    };

    // ---- the C interpreter on the world -----------------------------------

    World* cw; // the world the C context's functions use
    OpenMWContext* cctx; // the same answers as OpenMW's context gives

    ScriptContext makeCContext()
    {
        ScriptContext c{};
        c.get_local_short = [](void*, int i) { return cctx->getLocalShort(i); };
        c.get_local_long = [](void*, int i) { return cctx->getLocalLong(i); };
        c.get_local_float = [](void*, int i) { return cctx->getLocalFloat(i); };
        c.set_local_short = [](void*, int i, int v) { cctx->setLocalShort(i, v); };
        c.set_local_long = [](void*, int i, int v) { cctx->setLocalLong(i, v); };
        c.set_local_float = [](void*, int i, float v) { cctx->setLocalFloat(i, v); };
        c.message_box = [](void*, const char* m, const char* const* b, int n) {
            cctx->messageBox(m, std::vector<std::string>(b, b + n));
        };
        c.report = [](void*, const char* m) { cctx->report(m); };
        c.get_global_short = [](void*, const char* n) { return cctx->getGlobalShort(n); };
        c.get_global_long = [](void*, const char* n) { return cctx->getGlobalLong(n); };
        c.get_global_float = [](void*, const char* n) { return cctx->getGlobalFloat(n); };
        c.set_global_short = [](void*, const char* n, int v) { cctx->setGlobalShort(n, v); };
        c.set_global_long = [](void*, const char* n, int v) { cctx->setGlobalLong(n, v); };
        c.set_global_float = [](void*, const char* n, float v) { cctx->setGlobalFloat(n, v); };
        c.global_count = [](void*) { return static_cast<int>(cctx->getGlobals().size()); };
        c.global_name = [](void*, int i) { return textOf(cctx->getGlobals()[i]); };
        c.get_global_type = [](void*, const char* n) { return cctx->getGlobalType(n); };
        c.get_action_binding = [](void*, const char* a, char* out, size_t size) {
            std::snprintf(out, size, "%s", cctx->getActionBinding(a).c_str());
        };
        c.get_actor_name = [](void*) { return textOf(cctx->getActorName()); };
        c.get_npc_race = [](void*) { return textOf(cctx->getNPCRace()); };
        c.get_npc_class = [](void*) { return textOf(cctx->getNPCClass()); };
        c.get_npc_faction = [](void*) { return textOf(cctx->getNPCFaction()); };
        c.get_npc_rank = [](void*) { return textOf(cctx->getNPCRank()); };
        c.get_pc_name = [](void*) { return textOf(cctx->getPCName()); };
        c.get_pc_race = [](void*) { return textOf(cctx->getPCRace()); };
        c.get_pc_class = [](void*) { return textOf(cctx->getPCClass()); };
        c.get_pc_rank = [](void*) { return textOf(cctx->getPCRank()); };
        c.get_pc_next_rank = [](void*) { return textOf(cctx->getPCNextRank()); };
        c.get_pc_bounty = [](void*) { return cctx->getPCBounty(); };
        c.get_current_cell_name = [](void*) { return textOf(cctx->getCurrentCellName()); };
        c.member = [](void*, const char* id, const char* n, char type, bool g, char* why, size_t size) -> void* {
            try
            {
                Member& m = cctx->w.member(id, n, type, g);
                return type == 's' ? static_cast<void*>(&m.s) : type == 'l' ? static_cast<void*>(&m.l) : &m.f;
            }
            catch (const std::exception& e)
            {
                std::snprintf(why, size, "%s", e.what());
                return nullptr;
            }
        };
        return c;
    }

    void cGetSecondsPassed(ScriptRuntime* rt, uint32_t)
    {
        scriptvm_push_float(rt, 0.25f);
    }

    void cRandom(ScriptRuntime* rt, uint32_t)
    {
        if (!scriptvm_need(rt, 1))
            return;
        int32_t limit = scriptvm_at(rt, 0)->i;
        scriptvm_pop(rt);
        scriptvm_push_float(rt, static_cast<float>(limit / 2));
    }

    // ---- compiling ---------------------------------------------------------

    class TestCompilerContext : public Compiler::Context
    {
    public:
        bool canDeclareLocals() const override { return true; }
        char getGlobalType(const std::string& name) const override
        {
            World w;
            auto it = w.globals.find(lowerCase(name));
            return it == w.globals.end() ? ' ' : it->second.type;
        }
        std::pair<char, bool> getMemberType(const std::string& name, const ESM::RefId& id) const override
        {
            // "fargothscript" is a script; "fargoth" an object with a script.
            std::string n = lowerCase(name);
            char type = n == "count" || n == "missing" ? 's' : n == "total" ? 'l' : n == "mood" ? 'f' : ' ';
            return { type, !(id == "fargothscript") };
        }
        bool isId(const ESM::RefId& name) const override
        {
            return name == "player" || name == "fargoth" || name == "fargothscript";
        }
    };

    struct Compiled
    {
        Interpreter::Program program;
        std::vector<const char*> strings;
        ScriptProgram c{};
    };

    bool compile(const std::string& text, Compiled& out)
    {
        static Compiler::Extensions extensions;
        static bool registered = false;
        if (!registered)
        {
            Compiler::registerExtensions(extensions);
            registered = true;
        }
        TestCompilerContext context;
        context.setExtensions(&extensions);
        Compiler::StreamErrorHandler errors;
        Compiler::FileParser parser(errors, context);
        std::istringstream input(text);
        Compiler::Scanner scanner(errors, input, &extensions);
        try
        {
            scanner.scan(parser);
        }
        catch (const std::exception&)
        {
            return false;
        }
        if (!errors.isGood())
            return false;
        out.program = parser.getProgram();
        for (const auto& s : out.program.mStrings)
            out.strings.push_back(s.c_str());
        out.c.code = out.program.mInstructions.data();
        out.c.code_count = static_cast<uint32_t>(out.program.mInstructions.size());
        out.c.ints = out.program.mIntegers.data();
        out.c.int_count = static_cast<uint32_t>(out.program.mIntegers.size());
        out.c.floats = out.program.mFloats.data();
        out.c.float_count = static_cast<uint32_t>(out.program.mFloats.size());
        out.c.strings = out.strings.data();
        out.c.string_count = static_cast<uint32_t>(out.strings.size());
        return true;
    }

    // Runs a compiled program both ways and compares.
    void compare(const std::string& name, const Compiled& compiled)
    {
        World a;
        {
            Interpreter::Interpreter interpreter;
            Interpreter::installOpcodes(interpreter);
            interpreter.installSegment5<OpGetSecondsPassed>(Compiler::Misc::opcodeGetSecondsPassed);
            interpreter.installSegment5<OpRandom>(Compiler::Misc::opcodeRandom);
            OpenMWContext context(a);
            try
            {
                interpreter.run(compiled.program, context);
            }
            catch (const std::exception&)
            {
                a.failed = true;
            }
        }
        World b;
        {
            OpenMWContext context(b);
            cw = &b;
            cctx = &context;
            ScriptContext c = makeCContext();
            char error[128];
            b.failed = !scriptvm_run(&compiled.c, &c, error, sizeof error);
        }
        if (a.text() != b.text())
        {
            std::cout << "FAILED " << name << ":\n  OpenMW: " << a.text() << "\n  C:      " << b.text() << "\n";
            s_failures++;
        }
    }

    void check(const std::string& name, const std::string& text)
    {
        Compiled compiled;
        Debug::logSink = [](Debug::Level, const std::string& line) { std::cout << "  " << line << "\n"; };
        bool ok = compile(text, compiled);
        Debug::logSink = nullptr;
        if (!ok)
        {
            std::cout << "FAILED " << name << ": doesn't compile\n";
            s_failures++;
            return;
        }
        compare(name, compiled);
    }

    // Hand-made programs, for what the compiler never makes.
    void checkProgram(const std::string& name, std::vector<uint32_t> code, std::vector<int32_t> ints = {},
        std::vector<float> floats = {}, std::vector<std::string> strings = {})
    {
        Compiled compiled;
        compiled.program.mInstructions = std::move(code);
        compiled.program.mIntegers = std::move(ints);
        compiled.program.mFloats = std::move(floats);
        compiled.program.mStrings = std::move(strings);
        for (const auto& s : compiled.program.mStrings)
            compiled.strings.push_back(s.c_str());
        compiled.c = { compiled.program.mInstructions.data(),
            static_cast<uint32_t>(compiled.program.mInstructions.size()), compiled.program.mIntegers.data(),
            static_cast<uint32_t>(compiled.program.mIntegers.size()), compiled.program.mFloats.data(),
            static_cast<uint32_t>(compiled.program.mFloats.size()), compiled.strings.data(),
            static_cast<uint32_t>(compiled.strings.size()) };
        compare(name, compiled);
    }

    std::vector<std::string> openmwScripts(const std::string& path)
    {
        std::ifstream file(path);
        std::stringstream all;
        all << file.rdbuf();
        std::string text = all.str();
        std::vector<std::string> found;
        const std::string open = "R\"mwscript(", close = ")mwscript\"";
        for (std::size_t at = text.find(open); at != std::string::npos; at = text.find(open, at))
        {
            at += open.size();
            std::size_t end = text.find(close, at);
            if (end == std::string::npos)
                break;
            found.push_back(text.substr(at, end - at));
            at = end;
        }
        return found;
    }

    const char* const kScripts[][2] = {
        { "arithmetic", R"(begin arithmetic
short s
long l
float f
set s to 7 + 3 * 2 - 10 / 3
set l to -2147483647 - 1
set l to l - 1
set f to 1.5 * 4 - 0.25 / 2
set f to -f
set s to 40000
set l to s * 3
set f to l / 7
set s to f
end)" },
        { "comparisons", R"(begin comparisons
short a
short b
float x
set x to 2.5
if ( x > 2 )
  set a to 1
elseif ( x == 2.5 )
  set a to 2
else
  set a to 3
endif
if ( x <= 2.5 )
  if ( x >= 2.5 )
    set b to b + 1
  endif
endif
if ( x != 3 )
  set b to b + 10
endif
if ( a < 1 )
  set b to 99
endif
end)" },
        { "while", R"(begin while
short i
long total
while ( i < 10 )
  set i to i + 1
  if ( i == 7 )
    set total to total + 1000
  endif
  set total to total + i
endwhile
end)" },
        { "return", R"(begin return
short a
set a to 1
return
set a to 2
end)" },
        { "globals", R"(begin globals
short a
float f
set a to gshort + glong / 1000
set gshort to 70000
set glong to gfloat * 3
set gfloat to gfloat / 4
set f to gshort
end)" },
        { "members", R"(begin members
short a
long l
float f
set a to fargoth.count
set l to fargoth.total
set f to fargothscript.mood
set fargoth.count to a + 1
set fargoth.total to 123456
set fargothscript.mood to 0.75
set "fargoth".count to 5
set fargoth.count to 70000
set a to fargoth.count
set l to "fargoth".total
end)" },
        { "a member that isn't there", R"(begin nomember
short a
set a to fargoth.missing
set a to 2
end)" },
        { "setting one that isn't", R"(begin nomember2
short a
set fargoth.missing to 5
set a to 2
end)" },
        { "game opcodes", R"(begin gameopcodes
float f
float g
set f to GetSecondsPassed
set g to Random 101
end)" },
        { "division by zero", R"(begin divzero
short a
set a to 5
set a to a / 0
set a to 9
end)" },
        { "float division by zero", R"(begin fdivzero
float f
set f to 1.5 / 0.0
end)" },
        { "unknown game opcode", R"(begin unknownop
short a
set a to 1
Enable
set a to 2
end)" },
        { "message formats", R"(begin formats
short s
long l
float f
set s to -42
set l to 123456
set f to 3.14159
MessageBox "[%d] [%5d] [%-5d|] [%05d] [%+d] [% d] [%i] [%#d]" s s s s l l l l
MessageBox "[%f] [%.2f] [%8.3f] [%-8.1f|] [%08.2f] [%+.1f] [% f] [%#.0f]" f f f f f f f f
MessageBox "[%e] [%E] [%.3e] [%g] [%G] [%.2g] [%#g] [%12.4E]" f f f f f f f f
MessageBox "[%a] [%A] [%.2a] [%#a] [%12a] [%-12a|] [%012a] [%+a]" f f f f f f f f
MessageBox "[%s] [%8s] [%-8s|] [%08s] [%.3s] [%-08s|] [%S]" "abcdef" "ab" "ab" "ab" "abcdef" "ab" "x"
MessageBox "100%% sure, %5.1f%%, %q, %" f
MessageBox "Choose" "One" "Two" "Three"
end)" },
        { "huge widths", R"(begin hugewidths
float f
short s
set f to 2.5
set s to 7
MessageBox "[%600.2f] [%-300d|] [%99999999999d] [%.99999999999f] [%0400s]" f s s f "x"
end)" },
        { "float to int out of range", R"(begin floattoint
float f
long l
short s
set f to 3000000000.0
set l to f
set f to -3000000000.0
set s to f
set f to 100000000000000000000.0
set f to f * f
set l to f
end)" },
        { "defines", R"(begin defines
MessageBox "^PCName the %PCRace from ^cell; ^PCClass ^Class ^Name ^Race"
MessageBox "^PCRank ^PCNextRank ^Faction ^Rank bounty ^PCCrimeLevel"
MessageBox "^ActionActivate ^actionjump x"
MessageBox "^gshort ^gshortlonger ^glong ^gfloat ^nothing ^^PCName %%PCName ^"
MessageBox "%PCName"
end)" },
    };
}

int main()
{
    scriptvm_add(5, Compiler::Misc::opcodeGetSecondsPassed, cGetSecondsPassed);
    scriptvm_add(5, Compiler::Misc::opcodeRandom, cRandom);

    int count = 0;
    for (const auto& [name, text] : kScripts)
    {
        check(name, text);
        count++;
    }
    for (const auto& text : openmwScripts("openmw/testscripts.cpp"))
    {
        Compiled compiled;
        if (compile(text, compiled)) // some are made to fail to compile
        {
            compare("OpenMW's " + text.substr(0, text.find('\n')), compiled);
            count++;
        }
    }

    // Programs the compiler doesn't make: errors must stop both the same way.
    const uint32_t push = 0, jumpForward = 1u << 24, seg5 = 0xC8000000u;
    checkProgram("underflow", { seg5 | 9 });                             // add with nothing
    checkProgram("bad int literal", { push | 3, seg5 | 4 }, { 1 });      // index 3 of 1
    checkProgram("bad float literal", { push | 0, seg5 | 5 });           // no floats
    checkProgram("bad string literal", { push | 0, seg5 | 42 });         // no strings
    checkProgram("infinite loop", { jumpForward | 0 });                  // a jump of 0
    checkProgram("unknown segment", { 0x40000000u });                    // segment 1
    checkProgram("unknown segment 0 opcode", { 5u << 24 });
    checkProgram("unknown segment 3 opcode", { 0xC0000000u | (7u << 8) });
    {
        // The port says which game opcode stopped it (to name the function).
        int segment = 0;
        uint32_t opcode = 0;
        if (!scriptvm_unknown(&segment, &opcode) || segment != 3 || opcode != 7)
        {
            std::cout << "scriptvm_unknown: not segment 3, opcode 7\n";
            s_failures++;
        }
    }
    checkProgram("unknown segment 2 opcode", { 0x80000000u | (3u << 20) });
    checkProgram("jump past the end", { jumpForward | 100 });
    {
        int segment = 0;
        uint32_t opcode = 0;
        if (scriptvm_unknown(&segment, &opcode))
        {
            std::cout << "scriptvm_unknown: still set after a run that didn't meet one\n";
            s_failures++;
        }
    }
    {
        // Guar's own: a run can go on past an instruction nobody added, which
        // takes its values with it (a segment 3 one its optional ones too).
        const uint32_t code[] = { push | 0, push | 7, push | 1, push | 2, 0xC0000000u | (7u << 8) | 1,
            push | 3, seg5 | 9, seg5 | 0, push | 0, seg5 | 0x1ffff };
        const ScriptProgram program{ .code = code, .code_count = 8 };
        ScriptContext context{};
        char error[128];
        static int s_passed;
        if (scriptvm_run(&program, &context, error, sizeof error))
        {
            std::cout << "passing over: went on without being let\n";
            s_failures++;
        }
        context.pass_over = [](void*, int segment, uint32_t opcode) {
            s_passed++;
            return segment == 3 && opcode == 7 ? 1 : -1;
        };
        // Only 7 is left, 3 is added to it, and that's kept: with less left the
        // run fails, with more it isn't 10.
        static int s_sum;
        context.set_local_short = [](void*, int, int value) { s_sum = value; };
        if (!scriptvm_run(&program, &context, error, sizeof error) || s_passed != 1 || s_sum != 10)
        {
            std::cout << "passing over: " << error << ", " << s_passed << " times\n";
            s_failures++;
        }
        const ScriptProgram more{ .code = code, .code_count = 10 };
        if (scriptvm_run(&more, &context, error, sizeof error))
        {
            std::cout << "passing over: went on past what it wasn't let\n";
            s_failures++;
        }
    }
    checkProgram("store short then stop", { push | 2, push | 70000, seg5 | 0 });
    checkProgram("report", { push | 5, push | 0, seg5 | 58 }, {}, {}, { "report %d and ^PCName" });
    checkProgram("report with too little", { push | 0, seg5 | 58 }, {}, {}, { "report %d" });
    count += 13;

    if (s_failures)
    {
        std::cout << s_failures << " of " << count << " scripts differ\n";
        return 1;
    }
    std::cout << "scriptvm: " << count << " scripts run the same as in OpenMW's interpreter\n";
    return 0;
}

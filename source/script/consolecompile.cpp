// A console line through OpenMW's compiler (script/consolecompile.h).
#include <cstdio>
#include <exception>
#include <new>
#include <sstream>
#include <string>
#include <vector>

#include <components/compiler/context.hpp>
#include <components/compiler/errorhandler.hpp>
#include <components/compiler/exception.hpp>
#include <components/compiler/extensions.hpp>
#include <components/compiler/extensions0.hpp>
#include <components/compiler/lineparser.hpp>
#include <components/compiler/locals.hpp>
#include <components/compiler/output.hpp>
#include <components/compiler/scanner.hpp>
#include <components/debug/debuglog.hpp>
#include <components/esm/refid.hpp>

#include "script/consolecompile.h"

namespace
{
    const ConsoleCompileGame* s_game;
    Compiler::Extensions* s_extensions;

    void say(const char* text)
    {
        if (s_game && s_game->report)
            s_game->report(text);
    }

    void say(const std::string& text)
    {
        say(text.c_str());
    }

    // MWScript::CompilerContext, Type_Console.
    class Context : public Compiler::Context
    {
    public:
        bool canDeclareLocals() const override { return false; }

        char getGlobalType(const std::string& name) const override
        {
            return s_game->global_type(name.c_str());
        }

        std::pair<char, bool> getMemberType(const std::string& name, const ESM::RefId& id) const override
        {
            bool reference = false;
            char type = s_game->member_type(id.getRefIdString().c_str(), name.c_str(), &reference);
            return { type, reference };
        }

        bool isId(const ESM::RefId& name) const override
        {
            return s_game->is_id(name.getRefIdString().c_str());
        }
    };

    // MWGui::Console's ErrorHandler.
    class Errors : public Compiler::ErrorHandler
    {
        void report(const std::string& message, const Compiler::TokenLoc& loc, Type type) override
        {
            std::ostringstream where;
            where << "column " << loc.mColumn << " (" << loc.mLiteral << "):";
            say(where.str());
            say((type == ErrorMessage ? "error: " : "warning: ") + message);
        }

        void report(const std::string& message, Type type) override
        {
            say((type == ErrorMessage ? "error: " : "warning: ") + message);
        }
    };

    // What a compiled line's program points at: in the arena, until it ends.
    struct Compiled
    {
        Interpreter::Program program;
        std::vector<const char*> strings;
    };

    void logLine(Debug::Level, const std::string& line)
    {
        say(line);
    }
}

extern "C" void consolecompile_init(const ConsoleCompileGame* game)
{
    s_game = game;
    Debug::logSink = logLine;
    if (!s_extensions)
    {
        s_extensions = new Compiler::Extensions;
        Compiler::registerExtensions(*s_extensions, true); // the console's (OpenMW's setting)
    }
}

extern "C" bool consolecompile_line(
    const char* line, const char* local_names, const int counts[3], ScriptProgram* out)
{
    try
    {
        Compiler::Locals locals;
        const char* name = local_names;
        static const char k_types[3] = { 's', 'l', 'f' };
        for (int t = 0; t < 3 && name; t++)
            for (int i = 0; i < counts[t]; i++, name += std::string(name).size() + 1)
                locals.declare(k_types[t], name);

        Errors errors;
        Context context;
        context.setExtensions(s_extensions);
        Compiler::Output output(locals);
        std::istringstream input(std::string(line) + "\n\n"); // as OpenMW's: command + "\n", + '\n'
        Compiler::Scanner scanner(errors, input, context.getExtensions());
        Compiler::LineParser parser(
            errors, context, output.getLocals(), output.getLiterals(), output.getCode(), true);
        try
        {
            scanner.scan(parser);
        }
        catch (const Compiler::SourceException&)
        {
            return false; // already reported through the error handler
        }
        if (!errors.isGood())
            return false;

        Compiled* compiled = new Compiled{ output.getProgram(), {} };
        for (const std::string& s : compiled->program.mStrings)
            compiled->strings.push_back(s.c_str());
        const Interpreter::Program& p = compiled->program;
        out->code = reinterpret_cast<const uint32_t*>(p.mInstructions.data());
        out->code_count = static_cast<uint32_t>(p.mInstructions.size());
        out->ints = reinterpret_cast<const int32_t*>(p.mIntegers.data());
        out->int_count = static_cast<uint32_t>(p.mIntegers.size());
        out->floats = p.mFloats.data();
        out->float_count = static_cast<uint32_t>(p.mFloats.size());
        out->strings = compiled->strings.data();
        out->string_count = static_cast<uint32_t>(compiled->strings.size());
        return true; // dropped with the arena
    }
    // Nothing allocated from here: the arena may be full, and a second
    // bad_alloc here would end the game (std::terminate).
    catch (const std::bad_alloc&)
    {
        say("Error: the line is too long for the console's memory");
    }
    catch (const std::exception& error)
    {
        char text[192];
        std::snprintf(text, sizeof text, "Error: %s", error.what());
        say(text);
    }
    return false;
}

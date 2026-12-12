// scriptc: compiles the game's scripts with OpenMW's script compiler
// (third_party/openmw/components/compiler), on the PC, for the converter.
//
// The converter writes what the compiler needs to know about the game into
// one file (docs/formats.md, "Script compiler input"), fields separated by
// tabs (IDs can have spaces):
//
//   GUARSCRIPTS 1
//   global <name> <s|l|f>          a global variable (GLOB) and its type
//   object <id> <script>           a record a script can name (OpenMW's
//                                  CompilerContext::isId), and its script
//                                  ("-" for none)
//   script <id> <bytes>            a script's text: the next <bytes> bytes
//
// and the compiler is asked what OpenMW's CompilerContext asks the game:
// whether a name is an ID, a global's type, and a member variable's type
// (in a script by its name, or in the script of the object named; the
// script's locals found by OpenMW's QuickFileParser, as ScriptManager::
// getLocals does). Each script is compiled as ScriptManager::compile does,
// with warnings on (OpenMW's default).
//
// Output, a line each, tab-separated: "ok <script> <instructions> <shorts>
// <longs> <floats> <warnings>", or "failed <script> <errors>", after the
// compiler's own lines ("Error: <script> line L, column C (text): message",
// "Warning: ..."); and last "total <scripts> <compiled> <failed> <warnings>".
//
// Usage: scriptc INPUT [SCRIPT...]   (only those scripts, if named)
//
// Built with the host's C++ compiler: make scriptc.

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <components/compiler/context.hpp>
#include <components/compiler/exception.hpp>
#include <components/compiler/extensions.hpp>
#include <components/compiler/extensions0.hpp>
#include <components/compiler/fileparser.hpp>
#include <components/compiler/locals.hpp>
#include <components/compiler/quickfileparser.hpp>
#include <components/compiler/scanner.hpp>
#include <components/compiler/streamerrorhandler.hpp>
#include <components/debug/debuglog.hpp>
#include <components/esm/refid.hpp>
#include <components/misc/strings/lower.hpp>

namespace
{
    using Misc::StringUtils::lowerCase;

    struct Game
    {
        std::map<std::string, char> globals; // by lowercase name
        std::map<std::string, std::string> objects; // lowercase ID -> lowercase script, or ""
        std::map<std::string, std::string> scriptText; // lowercase ID -> text
        std::vector<std::string> scriptOrder; // IDs as written, in file order
    };

    bool readGame(std::istream& in, Game& game, std::string& error)
    {
        std::string line;
        if (!std::getline(in, line) || line != "GUARSCRIPTS 1")
        {
            error = "not a scriptc input (no \"GUARSCRIPTS 1\" line)";
            return false;
        }
        while (std::getline(in, line))
        {
            if (line.empty())
                continue;
            std::vector<std::string> fields;
        std::size_t start = 0;
        for (;;)
        {
            std::size_t tab = line.find('\t', start);
            fields.push_back(line.substr(start, tab == std::string::npos ? tab : tab - start));
            if (tab == std::string::npos)
                break;
            start = tab + 1;
        }
        fields.resize(3);
        const std::string& kind = fields[0];
        const std::string& name = fields[1];
            if (kind == "global")
            {
                game.globals[lowerCase(name)] = fields[2].empty() ? ' ' : fields[2][0];
            }
            else if (kind == "object")
            {
                game.objects[lowerCase(name)] = fields[2] == "-" ? std::string() : lowerCase(fields[2]);
            }
            else if (kind == "script")
            {
                std::size_t bytes = std::strtoul(fields[2].c_str(), nullptr, 10);
                std::string text(bytes, '\0');
                if (!in.read(text.data(), static_cast<std::streamsize>(bytes)))
                {
                    error = "script " + name + " is cut short";
                    return false;
                }
                game.scriptText[lowerCase(name)] = text;
                game.scriptOrder.push_back(name);
            }
            else
            {
                error = "unknown line: " + line;
                return false;
            }
        }
        return true;
    }

    class GameContext : public Compiler::Context
    {
        const Game& mGame;
        Compiler::StreamErrorHandler& mErrorHandler;
        mutable std::map<std::string, Compiler::Locals> mLocals;

    public:
        GameContext(const Game& game, Compiler::StreamErrorHandler& errorHandler)
            : mGame(game)
            , mErrorHandler(errorHandler)
        {
        }

        bool canDeclareLocals() const override { return true; }

        char getGlobalType(const std::string& name) const override
        {
            auto it = mGame.globals.find(lowerCase(name));
            return it == mGame.globals.end() ? ' ' : it->second;
        }

        // OpenMW's ScriptManager::getLocals: a script's declarations, found
        // by parsing it quickly, kept once found.
        const Compiler::Locals& localsOf(const std::string& script) const
        {
            auto found = mLocals.find(script);
            if (found != mLocals.end())
                return found->second;
            Compiler::Locals& locals = mLocals[script];
            auto text = mGame.scriptText.find(script);
            if (text == mGame.scriptText.end())
                return locals;
            const Compiler::ContextOverride label(mErrorHandler, text->first + "[local variables]");
            std::istringstream stream(text->second);
            Compiler::QuickFileParser parser(mErrorHandler, *this, locals);
            Compiler::Scanner scanner(mErrorHandler, stream, getExtensions());
            try
            {
                scanner.scan(parser);
            }
            catch (const std::exception&)
            {
                locals.clear();
            }
            return locals;
        }

        std::pair<char, bool> getMemberType(const std::string& name, const ESM::RefId& id) const override
        {
            std::string key = lowerCase(id.getRefIdString());
            std::string script;
            bool reference = false;
            if (mGame.scriptText.count(key))
                script = key;
            else
            {
                auto object = mGame.objects.find(key);
                if (object != mGame.objects.end())
                    script = object->second;
                reference = true;
            }
            char type = ' ';
            if (!script.empty())
                type = localsOf(script).getType(lowerCase(name));
            return { type, reference };
        }

        bool isId(const ESM::RefId& name) const override
        {
            std::string key = lowerCase(name.getRefIdString());
            return mGame.objects.count(key) || mGame.scriptText.count(key);
        }
    };

    void printLine(Debug::Level, const std::string& line)
    {
        std::cout << line << "\n";
    }
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: scriptc INPUT [SCRIPT...]\n";
        return 2;
    }
    std::ifstream in(argv[1], std::ios::binary);
    if (!in)
    {
        std::cerr << "scriptc: can't read " << argv[1] << "\n";
        return 2;
    }
    Game game;
    std::string error;
    if (!readGame(in, game, error))
    {
        std::cerr << "scriptc: " << argv[1] << ": " << error << "\n";
        return 2;
    }
    std::set<std::string> only;
    for (int i = 2; i < argc; i++)
        only.insert(lowerCase(argv[i]));

    Debug::logSink = printLine;
    Compiler::Extensions extensions;
    Compiler::registerExtensions(extensions);
    Compiler::StreamErrorHandler errorHandler;
    GameContext context(game, errorHandler);
    context.setExtensions(&extensions);
    Compiler::FileParser parser(errorHandler, context);

    int compiled = 0, failed = 0, warnings = 0, total = 0;
    for (const std::string& name : game.scriptOrder)
    {
        if (!only.empty() && !only.count(lowerCase(name)))
            continue;
        total++;
        parser.reset();
        errorHandler.reset();
        errorHandler.setContext(name);
        bool ok = true;
        try
        {
            std::istringstream input(game.scriptText[lowerCase(name)]);
            Compiler::Scanner scanner(errorHandler, input, context.getExtensions());
            scanner.scan(parser);
            ok = errorHandler.isGood();
        }
        catch (const Compiler::SourceException&)
        {
            ok = false; // already reported through the error handler
        }
        catch (const std::exception& e)
        {
            std::cout << "Error: " << name << ": an exception was thrown: " << e.what() << "\n";
            ok = false;
        }
        warnings += errorHandler.countWarnings();
        if (ok)
        {
            const Compiler::Locals& locals = parser.getLocals();
            std::cout << "ok\t" << name << "\t" << parser.getProgram().mInstructions.size() << "\t"
                      << locals.get('s').size() << "\t" << locals.get('l').size() << "\t"
                      << locals.get('f').size() << "\t" << errorHandler.countWarnings() << "\n";
            compiled++;
        }
        else
        {
            std::cout << "failed\t" << name << "\t" << errorHandler.countErrors() << "\n";
            failed++;
        }
    }
    std::cout << "total\t" << total << "\t" << compiled << "\t" << failed << "\t" << warnings << "\n";
    return 0;
}

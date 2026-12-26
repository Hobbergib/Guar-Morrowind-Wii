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
//   result <key> <script> <bytes>  what a dialogue response does (INFO's BNAM):
//                                  the next <bytes> bytes, for a speaker with
//                                  this script ("-" for none)
//
// and the compiler is asked what OpenMW's CompilerContext asks the game:
// whether a name is an ID, a global's type, and a member variable's type
// (in a script by its name, or in the script of the object named; the
// script's locals found by OpenMW's QuickFileParser, as ScriptManager::
// getLocals does). Each script is compiled as ScriptManager::compile does,
// with warnings on (OpenMW's default), and each result as DialogueManager::
// compile does: a script without "begin" and "end", whose variables are the
// speaker's script's.
//
// Output, a line each, tab-separated: "ok <script> <instructions> <shorts>
// <longs> <floats> <warnings>", or "failed <script> <errors>", after the
// compiler's own lines ("Error: <script> line L, column C (text): message",
// "Warning: ..."); and last "total <scripts> <compiled> <failed> <warnings>".
//
// With --out FILE, the compiled scripts go into FILE as .gsc files (docs/
// formats.md, ".gsc: compiled script"), one after another: "GSCB", a count
// (u32), then for each its name's length (u16), its name, the .gsc's length
// (u32) and the .gsc. Big-endian. Scripts that fail are left out, as OpenMW
// ignores them.
//
// Usage: scriptc INPUT [--out FILE] [SCRIPT...]   (only those scripts, if named)
//        scriptc INPUT --results [--out FILE]     (the results, not the scripts)
//
// scriptc --functions lists the game's functions the compiler knows (its
// extensions), a line each: "function" or "instruction", the keyword, the
// segment, the opcode, the opcode with an explicit reference ("-" if there's
// none), opcodes in hexadecimal, and how many values it takes besides that
// reference and those that are optional, tab-separated.
//
// Built with the host's C++ compiler: make scriptc.

#include <cstdio>
#include <cstdlib>
#include <cstring>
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
#include <components/compiler/literals.hpp>
#include <components/compiler/locals.hpp>
#include <components/compiler/quickfileparser.hpp>
#include <components/compiler/scanner.hpp>
#include <components/compiler/scriptparser.hpp>
#include <components/compiler/streamerrorhandler.hpp>
#include <components/debug/debuglog.hpp>
#include <components/esm/refid.hpp>
#include <components/misc/strings/lower.hpp>

namespace
{
    using Misc::StringUtils::lowerCase;

    struct Result
    {
        std::string key;
        std::string script; // the speaker's, lowercase, or ""
        std::string text;
    };

    struct Game
    {
        std::map<std::string, char> globals; // by lowercase name
        std::map<std::string, std::string> objects; // lowercase ID -> lowercase script, or ""
        std::map<std::string, std::string> scriptText; // lowercase ID -> text
        std::vector<std::string> scriptOrder; // IDs as written, in file order
        std::vector<Result> results;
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
        fields.resize(4);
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
            else if (kind == "result")
            {
                std::size_t bytes = std::strtoul(fields[3].c_str(), nullptr, 10);
                std::string text(bytes, '\0');
                if (!in.read(text.data(), static_cast<std::streamsize>(bytes)))
                {
                    error = "result " + name + " is cut short";
                    return false;
                }
                game.results.push_back({ name, fields[2] == "-" ? std::string() : lowerCase(fields[2]), text });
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

        bool mResults = false; // MWScript::CompilerContext's Type_Dialogue, not Type_Full

    public:
        GameContext(const Game& game, Compiler::StreamErrorHandler& errorHandler, bool results)
            : mGame(game)
            , mErrorHandler(errorHandler)
            , mResults(results)
        {
        }

        bool canDeclareLocals() const override { return !mResults; }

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
            GameContext scripts(mGame, mErrorHandler, false); // the script manager's own
            scripts.setExtensions(getExtensions());
            Compiler::QuickFileParser parser(mErrorHandler, scripts, locals);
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

    void put16(std::string& out, uint32_t v)
    {
        out += static_cast<char>(v >> 8);
        out += static_cast<char>(v);
    }

    void put32(std::string& out, uint32_t v)
    {
        put16(out, v >> 16);
        put16(out, v & 0xffff);
    }

    // A compiled script as a .gsc: a 48-byte header, the instructions, the
    // integer and float literals, the string literals' offsets and their
    // text (each ending in NUL), then the local variables' names (shorts,
    // longs, floats; each ending in NUL).
    std::string gsc(const Interpreter::Program& program, const Compiler::Locals& locals)
    {
        std::string strings;
        std::vector<uint32_t> offsets;
        for (const std::string& literal : program.mStrings)
        {
            offsets.push_back(static_cast<uint32_t>(strings.size()));
            strings += literal;
            strings += '\0';
        }
        std::string out = "GSCR";
        put16(out, 1); // version
        put16(out, 0);
        put32(out, static_cast<uint32_t>(program.mInstructions.size()));
        put32(out, static_cast<uint32_t>(program.mIntegers.size()));
        put32(out, static_cast<uint32_t>(program.mFloats.size()));
        put32(out, static_cast<uint32_t>(program.mStrings.size()));
        put32(out, static_cast<uint32_t>(strings.size()));
        put16(out, static_cast<uint32_t>(locals.get('s').size()));
        put16(out, static_cast<uint32_t>(locals.get('l').size()));
        put16(out, static_cast<uint32_t>(locals.get('f').size()));
        out.resize(48, '\0');
        for (uint32_t code : program.mInstructions)
            put32(out, code);
        for (int32_t value : program.mIntegers)
            put32(out, static_cast<uint32_t>(value));
        for (float value : program.mFloats)
        {
            uint32_t bits;
            std::memcpy(&bits, &value, sizeof bits);
            put32(out, bits);
        }
        for (uint32_t offset : offsets)
            put32(out, offset);
        out += strings;
        for (char type : { 's', 'l', 'f' })
            for (const std::string& name : locals.get(type))
            {
                out += name;
                out += '\0';
            }
        return out;
    }

    void printLine(Debug::Level, const std::string& line)
    {
        std::cout << line << "\n";
    }
}

namespace
{
    // The segment and opcode of the last instruction OpenMW generates for a
    // keyword (with an explicit reference, the ID's literal comes first).
    // How many of a function's arguments the compiler leaves on the stack for
    // it, not counting optional ones (extensions.hpp's letters: those it
    // ignores leave nothing).
    int valuesOf(const Compiler::ScriptArgs& arguments)
    {
        int count = 0;
        for (const char c : arguments)
        {
            if (c == '/')
                break;
            count += std::strchr("xXzj", c) == nullptr;
        }
        return count;
    }

    std::string opcodeOf(const std::vector<Interpreter::Type_Code>& code, int* segment)
    {
        const Interpreter::Type_Code c = code.back();
        char text[16];
        if ((c >> 26) == 0x32)
        {
            *segment = 5;
            std::snprintf(text, sizeof text, "0x%x", c & 0x3ffffffu);
        }
        else
        {
            *segment = 3;
            std::snprintf(text, sizeof text, "0x%x", (c >> 8) & 0x3ffffu);
        }
        return text;
    }

    int listFunctions()
    {
        Compiler::Extensions extensions;
        Compiler::registerExtensions(extensions);
        std::vector<std::string> keywords;
        extensions.listKeywords(keywords);
        for (const std::string& name : keywords)
        {
            const int keyword = extensions.searchKeyword(name);
            for (int kind = 0; kind < 2; kind++)
            {
                Compiler::ScriptArgs arguments;
                char returnType = 0;
                bool explicitReference = true;
                const bool is = kind == 0
                    ? extensions.isFunction(keyword, returnType, arguments, explicitReference)
                    : extensions.isInstruction(keyword, arguments, explicitReference);
                if (!is)
                    continue;
                Compiler::Literals literals;
                std::vector<Interpreter::Type_Code> code;
                if (kind == 0)
                    extensions.generateFunctionCode(keyword, code, literals, "", 0);
                else
                    extensions.generateInstructionCode(keyword, code, literals, "", 0);
                int segment = 0;
                const std::string implicitCode = opcodeOf(code, &segment);
                std::string explicitCode = "-";
                if (explicitReference)
                {
                    code.clear();
                    if (kind == 0)
                        extensions.generateFunctionCode(keyword, code, literals, "x", 0);
                    else
                        extensions.generateInstructionCode(keyword, code, literals, "x", 0);
                    int unused = 0;
                    explicitCode = opcodeOf(code, &unused);
                }
                std::cout << (kind == 0 ? "function" : "instruction") << "\t" << name << "\t" << segment
                          << "\t" << implicitCode << "\t" << explicitCode << "\t" << valuesOf(arguments) << "\n";
            }
        }
        return 0;
    }
}

int main(int argc, char** argv)
{
    if (argc == 2 && std::string(argv[1]) == "--functions")
        return listFunctions();
    if (argc < 2)
    {
        std::cerr << "usage: scriptc INPUT [--results] [--out FILE] [SCRIPT...], or scriptc --functions\n";
        return 2;
    }
    std::string outPath;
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
    bool results = false;
    for (int i = 2; i < argc; i++)
    {
        if (std::string(argv[i]) == "--results")
        {
            results = true;
            continue;
        }
        if (std::string(argv[i]) == "--out" && i + 1 < argc)
            outPath = argv[++i];
        else
            only.insert(lowerCase(argv[i]));
    }
    std::string bundle;
    uint32_t bundled = 0;

    Debug::logSink = printLine;
    Compiler::Extensions extensions;
    Compiler::registerExtensions(extensions);
    Compiler::StreamErrorHandler errorHandler;
    GameContext context(game, errorHandler, false);
    context.setExtensions(&extensions);
    Compiler::FileParser parser(errorHandler, context);

    int compiled = 0, failed = 0, warnings = 0, total = 0;
    const auto done = [&](const std::string& name, const Interpreter::Program& program, const Compiler::Locals& locals) {
        std::cout << "ok\t" << name << "\t" << program.mInstructions.size() << "\t" << locals.get('s').size()
                  << "\t" << locals.get('l').size() << "\t" << locals.get('f').size() << "\t"
                  << errorHandler.countWarnings() << "\n";
        compiled++;
        if (outPath.empty())
            return;
        // A result's variables are its speaker's script's, in that one's file: so results that are the
        // same for different scripts are the same here too.
        std::string file = gsc(program, results ? Compiler::Locals() : locals);
        put16(bundle, static_cast<uint32_t>(name.size()));
        bundle += name;
        put32(bundle, static_cast<uint32_t>(file.size()));
        bundle += file;
        bundled++;
    };
    const auto notDone = [&](const std::string& name) {
        std::cout << "failed\t" << name << "\t" << errorHandler.countErrors() << "\n";
        failed++;
    };
    for (const std::string& name : game.scriptOrder)
    {
        if (results || (!only.empty() && !only.count(lowerCase(name))))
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
            done(name, parser.getProgram(), parser.getLocals());
        else
            notDone(name);
    }

    GameContext dialogue(game, errorHandler, true);
    dialogue.setExtensions(&extensions);
    for (const Result& result : game.results)
    {
        if (!results)
            break;
        total++;
        Compiler::Locals locals;
        if (!result.script.empty())
            locals = dialogue.localsOf(result.script);
        errorHandler.reset();
        errorHandler.setContext(result.key);
        Compiler::ScriptParser parser(errorHandler, dialogue, locals, false);
        bool ok = true;
        try
        {
            std::istringstream input(result.text + "\n");
            Compiler::Scanner scanner(errorHandler, input, dialogue.getExtensions());
            scanner.scan(parser);
            ok = errorHandler.isGood();
        }
        catch (const Compiler::SourceException&)
        {
            ok = false; // already reported through the error handler
        }
        catch (const std::exception& e)
        {
            std::cout << "Error: " << result.key << ": an exception was thrown: " << e.what() << "\n";
            ok = false;
        }
        warnings += errorHandler.countWarnings();
        if (ok)
            done(result.key, parser.getProgram(), Compiler::Locals()); // its variables are the speaker's
        else
            notDone(result.key);
    }

    if (!outPath.empty())
    {
        std::string head = "GSCB";
        put32(head, bundled);
        std::ofstream out(outPath, std::ios::binary);
        out << head << bundle;
        if (!out)
        {
            std::cerr << "scriptc: can't write " << outPath << "\n";
            return 2;
        }
    }
    std::cout << "total\t" << total << "\t" << compiled << "\t" << failed << "\t" << warnings << "\n";
    return 0;
}

// Tests for script/consolecompile.cpp and consolearena.cpp: console lines
// compiled by OpenMW's compiler, as OpenMW's console compiles them, and run
// by the C interpreter, every C++ allocation of a line in the arena.
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

extern "C"
{
#include "script/consolearena.h"
#include "script/consolecompile.h"
#include "script/scriptvm.h"
}

static int s_failures;
#define CHECK(x)                                                                                   \
    do                                                                                             \
    {                                                                                              \
        if (!(x))                                                                                  \
        {                                                                                          \
            std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #x);                            \
            s_failures++;                                                                          \
        }                                                                                          \
    } while (0)

// The compiler's and the interpreter's reports: plain C memory, since
// nothing a line allocates may outlive it (the arena).
static char s_said[8192];

static void add_said(const char* text)
{
    std::strncat(s_said, text, sizeof s_said - std::strlen(s_said) - 2);
    std::strcat(s_said, "\n");
}
static std::map<std::string, int> s_ints = { { "testglobal", 4 } };
static std::map<std::string, float> s_floats = { { "testfloat", 1.5f } };
static int s_count; // the selected object's script's short "count"

static std::string lower(const char* s)
{
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return out;
}

static char globalType(const char* name)
{
    std::string n = lower(name);
    return s_ints.count(n) ? 's' : s_floats.count(n) ? 'f' : ' ';
}

static bool isId(const char* name)
{
    std::string n = lower(name);
    return n == "player" || n == "fargoth" || n == "npcscript";
}

static char memberType(const char* id, const char* name, bool* reference)
{
    *reference = lower(id) == "fargoth";
    return (lower(id) == "fargoth" || lower(id) == "npcscript") && lower(name) == "talked" ? 's' : ' ';
}

static void report(const char* message)
{
    add_said(message);
}

static const ConsoleCompileGame k_game = { globalType, isId, memberType, report };

static ScriptContext context()
{
    ScriptContext c{};
    c.get_local_short = [](void*, int i) { return i == 0 ? s_count : 0; };
    c.get_local_long = [](void*, int) { return 0; };
    c.get_local_float = [](void*, int) { return 0.0f; };
    c.set_local_short = [](void*, int i, int v) {
        if (i == 0)
            s_count = v;
    };
    c.set_local_long = [](void*, int, int) {};
    c.set_local_float = [](void*, int, float) {};
    c.message_box = [](void*, const char* m, const char* const*, int) { add_said(m); };
    c.report = [](void*, const char* m) { add_said(m); };
    c.get_global_short = [](void*, const char* n) { return s_ints[lower(n)]; };
    c.get_global_long = [](void*, const char* n) { return s_ints[lower(n)]; };
    c.get_global_float = [](void*, const char* n) { return s_floats[lower(n)]; };
    c.set_global_short = [](void*, const char* n, int v) { s_ints[lower(n)] = v; };
    c.set_global_long = [](void*, const char* n, int v) { s_ints[lower(n)] = v; };
    c.set_global_float = [](void*, const char* n, float v) { s_floats[lower(n)] = v; };
    c.global_count = [](void*) { return 0; };
    c.global_name = [](void*, int) { return ""; };
    c.get_global_type = [](void*, const char* n) { return globalType(n); };
    return c;
}

// Compiles and runs a line as the console does; true if both did.
static bool line(const char* text, const char* names = nullptr, std::vector<int> counts = { 0, 0, 0 })
{
    s_said[0] = '\0';
    consolearena_begin();
    ScriptProgram program;
    bool ok = consolecompile_line(text, names, counts.data(), &program);
    if (ok)
    {
        ScriptContext c = context();
        char error[128];
        ok = scriptvm_run(&program, &c, error, sizeof error);
        if (!ok)
        {
            add_said("Error: ");
            add_said(error);
        }
    }
    consolearena_end();
    return ok;
}

static bool said(const char* text)
{
    return std::strstr(s_said, text) != nullptr;
}

alignas(16) static unsigned char s_arena[64 * 1024];

int main()
{
    consolearena_init(s_arena, sizeof s_arena);
    consolecompile_init(&k_game);

    // An instruction, and expressions printing their values (OpenMW's
    // console: "%d" for integers, "%f" for floats).
    CHECK(line("set TestGlobal to 5"));
    CHECK(s_ints["testglobal"] == 5);
    CHECK(line("TestGlobal + 2"));
    CHECK(said("7"));
    CHECK(line("TestFloat * 2"));
    CHECK(said("3.000000"));
    CHECK(line("set testfloat to testglobal / 2.0"));
    CHECK(s_floats["testfloat"] == 2.5f);

    // The selected object's script's variables.
    CHECK(line("set count to 3", "count", { 1, 0, 0 }));
    CHECK(s_count == 3);
    CHECK(line("count * 10", "count", { 1, 0, 0 }));
    CHECK(said("30"));

    // Errors as OpenMW's console prints them.
    CHECK(!line("set TestGlobal to"));
    CHECK(said("error: "));
    CHECK(said("column "));
    CHECK(!line("nobody->getpos x")); // not an ID
    CHECK(said("error: "));

    // Explicit references to IDs compile (GetPos isn't in this test's
    // interpreter, so it stops there).
    CHECK(!line("fargoth->getpos x"));
    CHECK(said("unknown opcode"));
    CHECK(!said("error: "));

    // A line's memory is the arena's, and goes with it.
    CHECK(consolearena_last_peak() > 0 && consolearena_last_peak() < sizeof s_arena);
    line("set TestGlobal to TestGlobal + 1");
    size_t peak = consolearena_peak(), first = consolearena_last_peak();
    for (int i = 0; i < 1999; i++)
        line("set TestGlobal to TestGlobal + 1");
    CHECK(s_ints["testglobal"] == 2005);
    CHECK(consolearena_last_peak() == first); // nothing kept from one line to the next
    CHECK(consolearena_peak() == peak);

    // Too long for the arena: said, not a crash.
    consolearena_init(s_arena, 512);
    CHECK(!line("set TestGlobal to TestGlobal + 1 + 2 + 3 + 4 + 5 + 6 + 7 + 8 + 9"));
    CHECK(said("too long for the console's memory"));
    // Whatever room is left when it runs out, saying so allocates nothing
    // (a second bad_alloc in the handler would end the program).
    for (size_t size = 256; size <= 1024; size += 8)
    {
        consolearena_init(s_arena, size);
        if (!line("set TestGlobal to TestGlobal + 1 + 2 + 3 + 4 + 5 + 6 + 7 + 8 + 9"))
            CHECK(said("too long for the console's memory"));
    }
    consolearena_init(s_arena, sizeof s_arena);
    CHECK(line("set TestGlobal to 1"));

    if (s_failures)
    {
        std::printf("consolecompile: %d checks failed\n", s_failures);
        return 1;
    }
    std::printf("consolecompile: all tests passed\n");
    return 0;
}

// Runs OpenMW's MWScript tests (testscripts.cpp, from OpenMW's
// apps/openmw_tests/mwscript) against the compiler and interpreter in
// third_party/openmw.
#include <gtest/gtest.h>

int main()
{
    for (const auto& [name, run] : ::testing::mini::tests())
    {
        int before = ::testing::mini::failures();
        run();
        if (::testing::mini::failures() != before)
            std::cout << "  in " << name << "\n";
    }
    if (::testing::mini::failures())
    {
        std::cout << ::testing::mini::failures() << " check(s) failed\n";
        return 1;
    }
    std::cout << "mwscript: all " << ::testing::mini::tests().size() << " OpenMW tests passed\n";
    return 0;
}

// The little of GoogleTest that OpenMW's MWScript tests use (TEST_F and
// EXPECT_*), so tests/host/openmw/testscripts.cpp builds unchanged with
// nothing to install. Failures print and the run carries on; main() returns
// nonzero if any check failed.
#ifndef GUAR_MINI_GTEST_H
#define GUAR_MINI_GTEST_H

#include <functional>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace testing
{
class Test
{
  public:
    virtual ~Test() = default;

  protected:
    virtual void SetUp()
    {
    }
    virtual void TearDown()
    {
    }
};

namespace mini
{
inline std::vector<std::pair<std::string, std::function<void()>>> &tests()
{
    static std::vector<std::pair<std::string, std::function<void()>>> all;
    return all;
}
inline int &failures()
{
    static int count = 0;
    return count;
}
inline int add(const char *name, std::function<void()> run)
{
    tests().emplace_back(name, std::move(run));
    return 0;
}
inline void fail(const char *file, int line, const std::string &what)
{
    std::cout << file << ":" << line << ": FAILED: " << what << "\n";
    failures()++;
}
} // namespace mini
} // namespace testing

#define TEST_F(fixture, name)                                                  \
    struct fixture##_##name : fixture {                                        \
        void TestBody();                                                       \
        static void guar_run_()                                                \
        {                                                                      \
            fixture##_##name test;                                             \
            test.SetUp();                                                      \
            test.TestBody();                                                   \
            test.TearDown();                                                   \
        }                                                                      \
    };                                                                         \
    [[maybe_unused]] const int fixture##_##name##_added =                      \
        ::testing::mini::add(#fixture "." #name, fixture##_##name::guar_run_); \
    void fixture##_##name::TestBody()

// Fails the test and returns from it.
#define FAIL() return ::testing::mini::fail(__FILE__, __LINE__, "FAIL()")

#define EXPECT_TRUE(c)                                                        \
    do {                                                                      \
        if (!(c))                                                             \
            ::testing::mini::fail(__FILE__, __LINE__, "EXPECT_TRUE(" #c ")"); \
    } while (0)
#define EXPECT_FALSE(c)                                                        \
    do {                                                                       \
        if (c)                                                                 \
            ::testing::mini::fail(__FILE__, __LINE__, "EXPECT_FALSE(" #c ")"); \
    } while (0)
#define EXPECT_EQ(a, b)                                                             \
    do {                                                                            \
        if (!((a) == (b)))                                                          \
            ::testing::mini::fail(__FILE__, __LINE__, "EXPECT_EQ(" #a ", " #b ")"); \
    } while (0)
#define EXPECT_THROW(statement, exception)                                             \
    do {                                                                               \
        bool thrown = false;                                                           \
        try {                                                                          \
            statement;                                                                 \
        } catch (const exception &) {                                                  \
            thrown = true;                                                             \
        }                                                                              \
        if (!thrown)                                                                   \
            ::testing::mini::fail(__FILE__, __LINE__, "EXPECT_THROW(" #statement ")"); \
    } while (0)

#endif

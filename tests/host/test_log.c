/*
 * test_log.c - the log buffer: levels, flushing, and the console mirror.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/console.h"
#include "core/log.h"
#include "core/settings.h"

static int s_failures;

#define CHECK(cond, ...)                                  \
    do {                                                  \
        if (!(cond)) {                                    \
            s_failures++;                                 \
            printf("  FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                          \
            printf("\n");                                 \
        }                                                 \
    } while (0)

static char s_file[64 * 1024];
static size_t s_file_len;
static int s_writes;

static bool fake_writer(const char *text, size_t len)
{
    if (s_file_len + len < sizeof s_file) {
        memcpy(s_file + s_file_len, text, len);
        s_file_len += len;
        s_file[s_file_len] = '\0';
    }
    s_writes++;
    return true;
}

/* Another thread's writes: what it was handed, "written" when it's done. */
static char s_handed[LOG_BUFFER_SIZE + 1];
static bool s_busy;
static int s_hands;

static bool fake_background(const char *text, size_t len)
{
    if (s_busy)
        return false;
    memcpy(s_handed, text, len);
    s_handed[len] = '\0';
    s_busy = true;
    s_hands++;
    return true;
}

static double s_now = 12.5;

static double fake_clock(void)
{
    return s_now;
}

static void setup(void)
{
    settings_clear();
    console_reset();
    s_now = 12.5;
    log_init(fake_clock, false);
    s_file_len = 0;
    s_file[0] = '\0';
    s_writes = 0;
}

static void test_buffering_and_flush(void)
{
    setup();
    log_set_writer(fake_writer);
    log_info("test", "hello %d", 42);
    CHECK(s_writes == 0, "info lines wait in the buffer");
    log_flush();
    CHECK(s_writes == 1, "flush writes once (%d)", s_writes);
    CHECK(strcmp(s_file, "   12.500 info  test: hello 42\n") == 0, "line format: [%s]", s_file);
    log_flush();
    CHECK(s_writes == 1, "an empty flush writes nothing");

    log_warn("test", "careful");
    CHECK(s_writes == 1, "a warning waits for the next log_drain (%d writes)", s_writes);
    CHECK(strcmp(console_output_line(console_output_count() - 1), "warn test: careful") == 0,
          "mirrored to the console at once: %s", console_output_line(console_output_count() - 1));
    log_drain();
    CHECK(s_writes == 1, "not within a second of the last write");
    s_now = 13.6;
    log_drain();
    CHECK(s_writes == 2 && strstr(s_file, "warn  test: careful"),
          "written at the drain a second later (%d writes)", s_writes);

    log_warn("test", "again");
    log_warn("test", "and again");
    s_now = 13.7;
    log_drain();
    CHECK(s_writes == 2, "a burst of warnings waits out the second");
    s_now = 14.7;
    log_drain();
    CHECK(s_writes == 3 && strstr(s_file, "warn  test: and again"), "then goes in one write");
    log_drain();
    CHECK(s_writes == 3, "nothing waiting, nothing written");

    log_error("test", "broken");
    CHECK(s_writes == 4 && strstr(s_file, "error test: broken"), "errors are written at once");
}

/* In play another thread writes: the main loop never waits for the drive,
 * except for errors. */
static void test_background(void)
{
    setup();
    log_set_writer(fake_writer);
    log_set_background(fake_background);
    s_busy = false;
    s_hands = 0;
    log_warn("test", "first");
    log_drain();
    CHECK(s_hands == 1 && s_writes == 0, "handed over, not written here (%d, %d)", s_hands,
          s_writes);
    CHECK(strstr(s_handed, "test: first") != NULL, "the text: %s", s_handed);

    log_warn("test", "second");
    s_now += 1.5;
    log_drain();
    CHECK(s_hands == 1 && s_writes == 0, "still writing the first: the second waits");
    s_busy = false;
    log_drain();
    CHECK(s_hands == 2 && strstr(s_handed, "test: second") != NULL, "then it goes: %s", s_handed);
    CHECK(!strstr(s_handed, "first"), "once each");

    log_error("test", "broken");
    CHECK(s_writes == 1 && strstr(s_file, "test: broken") != NULL, "errors there and then");

    /* A filling buffer goes the same way; with the writer stuck, it's
     * written here only once there's no room left. */
    s_file_len = 0;
    s_writes = 0;
    s_busy = false;
    int before = s_hands, lines = 0;
    while (s_hands == before && lines < 1000)
        log_info("test", "line %d with some padding to fill the buffer", lines++);
    CHECK(s_hands == before + 1 && s_writes == 0, "three-quarters full: handed over");
    while (!s_writes && lines < 2000)
        log_info("test", "line %d with some padding to fill the buffer", lines++);
    CHECK(s_writes == 1 && log_dropped() == 0, "stuck and full: written, nothing lost");
    log_flush();
    CHECK(s_writes == 2, "log_flush writes here");
}

static void test_levels(void)
{
    setup();
    log_set_writer(fake_writer);
    log_debug("test", "hidden");
    log_flush();
    CHECK(s_file_len == 0, "debug is off by default");
    console_run("set log.level 3");
    log_debug("test", "shown");
    log_flush();
    CHECK(strstr(s_file, "debug test: shown") != NULL, "debug after raising the level");
    console_run("set log.level 0");
    log_warn("test", "quiet");
    CHECK(strstr(s_file, "quiet") == NULL, "warnings hidden at level 0");
}

static void test_before_writer_and_overflow(void)
{
    setup();
    log_info("test", "early");
    log_set_writer(fake_writer);
    log_flush();
    CHECK(strstr(s_file, "early") != NULL, "lines from before the writer are kept");

    setup(); /* no writer: the buffer fills, then drops */
    for (int i = 0; i < 2000; i++)
        log_info("test", "line %d with some padding to fill the buffer", i);
    CHECK(log_dropped() > 0, "a full buffer with no writer drops text");

    setup();
    log_set_writer(fake_writer);
    for (int i = 0; i < 2000; i++)
        log_info("test", "line %d with some padding to fill the buffer", i);
    log_flush();
    CHECK(log_dropped() == 0, "with a writer nothing is dropped (%zu)", log_dropped());
    CHECK(s_writes > 1, "a filling buffer flushes on its own (%d writes)", s_writes);
    CHECK(strstr(s_file, "line 1999 ") != NULL, "last line written");
}

static bool s_main_thread = true;
static int s_locks;

static bool fake_on_main_thread(void)
{
    return s_main_thread;
}

static void fake_lock(void)
{
    s_locks++;
}

static void fake_unlock(void)
{
    s_locks--;
}

static void test_other_threads(void)
{
    setup();
    log_set_writer(fake_writer);
    LogThreads threads = { fake_on_main_thread, fake_lock, fake_unlock };
    log_set_threads(&threads);

    s_main_thread = false;
    log_warn("loader", "cell %d failed", 7);
    CHECK(s_file_len == 0 && s_writes == 0, "another thread's warning waits for log_drain");
    CHECK(s_locks == 0, "lock and unlock pair up");
    s_main_thread = true;
    log_drain();
    CHECK(strstr(s_file, "12.500 warn  loader: cell 7 failed\n") != NULL,
          "drained with its own time and level, got: %s", s_file);

    s_main_thread = false;
    for (int i = 0; i < 20; i++)
        log_info("loader", "line %d", i);
    s_main_thread = true;
    log_drain();
    log_flush();
    CHECK(strstr(s_file, "loader: line 0\n") && strstr(s_file, "loader: line 15\n"),
          "the first 16 lines arrive in order");
    CHECK(!strstr(s_file, "loader: line 16\n"), "the rest don't fit");
    CHECK(strstr(s_file, "4 lines from other threads were lost") != NULL,
          "the lost lines are reported, got: %s", s_file);

    log_set_threads(NULL);
    s_main_thread = false; /* ignored without threads */
    log_info("loader", "direct");
    log_flush();
    CHECK(strstr(s_file, "loader: direct\n") != NULL, "without threads every call writes");
    s_main_thread = true;
}

/* log_quiet: into the log, not the console (which printed it itself). */
static void test_quiet(void)
{
    setup();
    log_set_writer(fake_writer);
    int before = console_output_count();
    log_quiet("console", "> set x to %d", 1);
    log_flush();
    CHECK(strstr(s_file, "info  console: > set x to 1") != NULL, "in the log: %s", s_file);
    CHECK(console_output_count() == before, "not on the console");
    log_info("test", "loud");
    CHECK(console_output_count() == before + 1, "info lines still are");
}

int main(void)
{
    test_quiet();
    test_buffering_and_flush();
    test_background();
    test_levels();
    test_before_writer_and_overflow();
    test_other_threads();

    if (s_failures) {
        printf("%d check(s) failed\n", s_failures);
        return EXIT_FAILURE;
    }
    printf("all log tests passed\n");
    return EXIT_SUCCESS;
}

/*
 * test_hitch.c - the frame profiler: the slowest frames and their parts.
 */
#include <stdio.h>
#include <string.h>

#include "core/console.h"
#include "core/hitch.h"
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

static uint64_t s_clock;

static uint64_t fake_now(void)
{
    return s_clock;
}

static void setup(void)
{
    settings_clear();
    console_reset();
    s_clock = 1000000;
    hitch_init(fake_now);
}

/* One frame: loading takes load_us and drawing draw_us, then the frame
 * reports cpu_ms of work (some of it unmarked) and gpu_ms. */
static void frame(uint32_t load_us, uint32_t draw_us, float cpu_ms, float gpu_ms)
{
    s_clock += load_us;
    hitch_mark("loading");
    s_clock += draw_us;
    hitch_mark("drawing");
    s_clock += 16667 - load_us - draw_us;
    hitch_begin(cpu_ms, gpu_ms, 16.7f);
}

static const HitchPart *part(const HitchFrame *f, const char *name)
{
    for (int i = 0; i < f->part_count; i++)
        if (strcmp(f->parts[i].name, name) == 0)
            return &f->parts[i];
    return NULL;
}

static void test_slowest_kept_with_their_parts(void)
{
    setup();
    hitch_begin(0, 0, 16.7f); /* the first frame starts */
    frame(1000, 5000, 7.0f, 2.0f);
    frame(9000, 5000, 15.0f, 4.0f); /* past its budget */
    frame(2000, 5000, 8.0f, 2.0f);

    uint32_t frames, over;
    hitch_counts(&frames, &over);
    CHECK(frames == 3 && over == 1, "3 frames, 1 over: got %u, %u", (unsigned)frames,
          (unsigned)over);

    HitchFrame f[HITCH_KEPT];
    int n = hitch_take(f, HITCH_KEPT, false);
    CHECK(n == 3, "3 frames kept, got %d", n);
    CHECK(f[0].number == 1 && f[1].number == 2 && f[2].number == 0,
          "the slowest first: got #%u, #%u, #%u", (unsigned)f[0].number, (unsigned)f[1].number,
          (unsigned)f[2].number);
    CHECK(f[0].parts[0].us == 9000 && strcmp(f[0].parts[0].name, "loading") == 0,
          "the slowest part first: %s %u", f[0].parts[0].name, (unsigned)f[0].parts[0].us);
    const HitchPart *other = part(&f[0], "other");
    CHECK(other && other->us == 1000, "1 ms of the work unmarked: %u",
          other ? (unsigned)other->us : 0u);
    const HitchPart *gpu = part(&f[0], "GPU wait");
    CHECK(gpu && gpu->us == 4000, "the GPU's wait: %u", gpu ? (unsigned)gpu->us : 0u);
    CHECK(f[0].frame_ms > 16.6f && f[0].frame_ms < 16.7f, "start to start: %.3f",
          (double)f[0].frame_ms);

    hitch_counts(&frames, &over);
    CHECK(frames == 0 && over == 0, "a look starts the count afresh");
    CHECK(hitch_take(f, HITCH_KEPT, false) == 0, "and the list");
    n = hitch_take(f, HITCH_KEPT, true);
    CHECK(n == 3 && f[0].number == 1, "the whole run's stays: %d", n);
}

static void test_only_the_slowest_stay(void)
{
    setup();
    hitch_begin(0, 0, 16.7f);
    for (int i = 0; i < 3 * HITCH_KEPT; i++)
        frame(100u + 100u * (uint32_t)i, 0, 1.0f + (float)i, 0.0f);
    HitchFrame f[HITCH_KEPT];
    int n = hitch_take(f, HITCH_KEPT, false);
    CHECK(n == HITCH_KEPT, "%d kept, got %d", HITCH_KEPT, n);
    for (int i = 0; i < n; i++)
        CHECK(f[i].number == (uint32_t)(3 * HITCH_KEPT - 1 - i), "kept #%u at %d",
              (unsigned)f[i].number, i);
}

/* A frame behind the loading screen: not counted, and the next one is. */
static void test_skipped(void)
{
    setup();
    hitch_begin(0, 0, 16.7f);
    hitch_skip();
    frame(90000, 0, 90.0f, 0.0f); /* ends the skipped one */
    frame(3000, 0, 3.0f, 0.0f);
    uint32_t frames, over;
    hitch_counts(&frames, &over);
    CHECK(frames == 1 && over == 0, "one frame counted: got %u, %u over", (unsigned)frames,
          (unsigned)over);
    HitchFrame f[HITCH_KEPT];
    int n = hitch_take(f, HITCH_KEPT, false);
    CHECK(n == 1 && f[0].number == 1 && f[0].parts[0].us == 3000, "the one after: %d", n);
}

static void test_same_part_marked_twice(void)
{
    setup();
    hitch_begin(0, 0, 16.7f);
    s_clock += 500;
    hitch_mark("loading");
    s_clock += 200;
    hitch_mark("drawing");
    s_clock += 700;
    hitch_mark("loading");
    hitch_begin(1.4f, 0.0f, 16.7f);
    HitchFrame f[1];
    CHECK(hitch_take(f, 1, false) == 1, "one frame");
    const HitchPart *load = part(&f[0], "loading");
    CHECK(load && load->us == 1200, "a part's marks add up: %u", load ? (unsigned)load->us : 0u);
    CHECK(f[0].part_count == 2, "no unmarked time: %d parts", f[0].part_count);
}

static void test_too_many_parts(void)
{
    static const char *const names[] = { "a", "b", "c", "d", "e", "f", "g", "h", "i", "j",
                                         "k", "l", "m", "n", "o", "p", "q", "r", "s", "t",
                                         "u", "v", "w", "x", "y", "z", "+", "-" };
    _Static_assert(sizeof names / sizeof names[0] >= HITCH_PARTS + 4, "more names");
    setup();
    hitch_begin(0, 0, 16.7f);
    for (int i = 0; i < HITCH_PARTS + 4; i++) {
        s_clock += 100;
        hitch_mark(names[i]);
    }
    hitch_begin((HITCH_PARTS + 4) * 0.1f, 0.0f, 16.7f);
    HitchFrame f[1];
    hitch_take(f, 1, false);
    uint32_t total = 0;
    for (int i = 0; i < f[0].part_count; i++)
        total += f[0].parts[i].us;
    CHECK(f[0].part_count == HITCH_PARTS && total == (HITCH_PARTS + 4) * 100u,
          "the rest go into the last: %d parts, %u us", f[0].part_count, (unsigned)total);
}

/* As the game marks a frame of the world (main.c, cellview.c): the wait for
 * the GPU and what no mark covered are still told apart from the last. */
static void test_the_games_parts_fit(void)
{
    static const char *const names[] = { "input",      "log",         "assets",    "menus",
                                         "cell slots", "world state", "streaming", "doors",
                                         "settling",   "actors",      "moving",    "scripts",
                                         "posing",     "draw 3D",     "draw 2D",   "thinking" };
    const int count = (int)(sizeof names / sizeof names[0]);
    setup();
    hitch_begin(0, 0, 16.7f);
    for (int i = 0; i < count; i++) {
        s_clock += 100;
        hitch_mark(names[i]);
    }
    hitch_begin(2.0f, 7.6f, 16.7f);
    HitchFrame f[1];
    hitch_take(f, 1, false);
    const HitchPart *thinking = part(&f[0], "thinking"), *other = part(&f[0], "other"),
                    *gpu = part(&f[0], "GPU wait");
    CHECK(thinking && thinking->us == 100, "thinking takes 0.1 ms: %u us",
          thinking ? (unsigned)thinking->us : 0u);
    CHECK(other && other->us == 400, "0.4 ms aren't marked");
    CHECK(gpu && gpu->us == 7600, "the wait for the GPU is its own part");
}

static void test_console_command(void)
{
    setup();
    hitch_begin(0, 0, 16.7f);
    frame(9000, 5000, 15.0f, 4.0f);
    console_run("hitches");
    bool found = false;
    for (int i = 0; i < console_output_count(); i++)
        if (strstr(console_output_line(i), "loading 9.0"))
            found = true;
    CHECK(found, "the command lists the frame's parts");
}

int main(void)
{
    test_slowest_kept_with_their_parts();
    test_only_the_slowest_stay();
    test_skipped();
    test_same_part_marked_twice();
    test_too_many_parts();
    test_the_games_parts_fit();
    test_console_command();
    if (s_failures) {
        printf("%d failure(s)\n", s_failures);
        return 1;
    }
    printf("hitch: all tests passed\n");
    return 0;
}

/*
 * test_framepace.c - checks when the 60 fps fail-safe drops to 30 and back.
 */
#include <stdio.h>
#include <stdlib.h>

#include "core/framepace.h"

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

#define REFRESH_MS (1000.0f / 60.0f)

/* Frames of busy_ms each for about seconds, shown as the TV would: one
 * refresh each, two while fallen back or when a frame misses. Returns how
 * many times it switched. */
static int run(FramePace *p, float busy_ms, float seconds)
{
    int switches = 0;
    for (float t = 0.0f; t < seconds;) {
        int refreshes = (p->fallen_back || busy_ms > REFRESH_MS) ? 2 : 1;
        float dt = refreshes * REFRESH_MS / 1000.0f;
        switches += framepace_update(p, busy_ms, REFRESH_MS, dt);
        t += dt;
    }
    return switches;
}

static void test_steady_60_stays(void)
{
    FramePace p;
    framepace_init(&p);
    CHECK(run(&p, 10.0f, 30.0f) == 0 && !p.fallen_back, "10 ms frames fell back");
}

static void test_spikes_dont_drop(void)
{
    FramePace p;
    framepace_init(&p);
    /* Three missed frames a second (a heavy cell loading, say). */
    for (int s = 0; s < 20; s++) {
        for (int i = 0; i < 3; i++)
            framepace_update(&p, 25.0f, REFRESH_MS, 2 * REFRESH_MS / 1000.0f);
        run(&p, 10.0f, 0.9f);
    }
    CHECK(!p.fallen_back, "occasional spikes dropped to 30");
    /* A burst of ten in a row, then fine. */
    framepace_init(&p);
    run(&p, 10.0f, 3.0f);
    for (int i = 0; i < 10; i++)
        framepace_update(&p, 25.0f, REFRESH_MS, 2 * REFRESH_MS / 1000.0f);
    run(&p, 10.0f, 3.0f);
    CHECK(!p.fallen_back, "one burst of ten missed frames dropped to 30");
}

static void test_consistent_misses_drop_and_recover(void)
{
    FramePace p;
    framepace_init(&p);
    run(&p, 10.0f, 2.0f);
    CHECK(run(&p, 18.0f, 2.0f) == 1 && p.fallen_back, "18 ms frames didn't drop to 30");
    CHECK(run(&p, 18.0f, 10.0f) == 0 && p.fallen_back, "went back while still slow");
    /* 14 ms fits a refresh but leaves too little room: stays at 30. */
    CHECK(run(&p, 14.0f, 10.0f) == 0 && p.fallen_back, "went back with only 14 ms of work");
    CHECK(run(&p, 10.0f, 2.5f) == 0 && p.fallen_back, "went back before 3 s of room");
    CHECK(run(&p, 10.0f, 1.0f) == 1 && !p.fallen_back, "didn't go back after 3 s of room");
    /* And the old misses are forgotten. */
    CHECK(run(&p, 10.0f, 5.0f) == 0 && !p.fallen_back, "dropped again on old misses");
}

int main(void)
{
    test_steady_60_stays();
    test_spikes_dont_drop();
    test_consistent_misses_drop_and_recover();
    if (s_failures) {
        printf("%d check(s) failed\n", s_failures);
        return EXIT_FAILURE;
    }
    printf("all framepace tests passed\n");
    return EXIT_SUCCESS;
}

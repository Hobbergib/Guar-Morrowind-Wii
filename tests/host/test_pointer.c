/*
 * test_pointer.c - checks the pointer filter's edge and dropout behavior.
 */
#include <stdio.h>
#include <stdlib.h>

#include "input/pointer.h"

static int s_failures;

#define CHECK(cond, ...)                                                                           \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            s_failures++;                                                                          \
            printf("  FAIL %s:%d: ", __FILE__, __LINE__);                                          \
            printf(__VA_ARGS__);                                                                   \
            printf("\n");                                                                          \
        }                                                                                          \
    } while (0)

#define LEFT   0.0f
#define RIGHT  640.0f
#define TOP    0.0f
#define BOTTOM 480.0f

static void feed(PointerState *p, int frames, bool tracking, float x, float y)
{
    for (int i = 0; i < frames; i++)
        pointer_update(p, tracking, x, y, LEFT, RIGHT, TOP, BOTTOM);
}

static void test_first_sample_jumps_then_smooths(void)
{
    PointerState p;
    pointer_init(&p);
    CHECK(!p.valid, "starts invalid");
    feed(&p, 1, true, 100.0f, 100.0f);
    CHECK(p.valid && p.x == 100.0f && p.y == 100.0f, "first sample should jump there");
    feed(&p, 1, true, 200.0f, 100.0f);
    CHECK(p.x > 100.0f && p.x < 200.0f, "should move part of the way (x=%.1f)", p.x);
    feed(&p, 60, true, 200.0f, 100.0f);
    CHECK(p.x > 198.0f, "should settle on the target (x=%.1f)", p.x);
}

static void test_jitter_is_ignored(void)
{
    PointerState p;
    pointer_init(&p);
    feed(&p, 1, true, 300.0f, 200.0f);
    feed(&p, 1, true, 301.0f, 200.5f);
    CHECK(p.x == 300.0f && p.y == 200.0f, "sub-pixel jitter moved the pointer");
}

static void test_tracks_past_the_edge(void)
{
    PointerState p;
    pointer_init(&p);
    feed(&p, 1, true, 600.0f, 240.0f);
    CHECK(p.on_screen, "should be on screen");
    feed(&p, 60, true, 700.0f, 240.0f);
    CHECK(p.valid && !p.on_screen, "past the right edge: still valid, not on screen");
    CHECK(p.x > RIGHT, "position should follow past the edge (x=%.1f)", p.x);
}

static void test_far_off_aim_is_limited(void)
{
    PointerState p;
    pointer_init(&p);
    feed(&p, 1, true, 5000.0f, -5000.0f);
    CHECK(p.x <= RIGHT * 1.25f + 0.01f && p.y >= -BOTTOM * 0.25f - 0.01f,
          "far-off aim should be limited (%.1f, %.1f)", p.x, p.y);
}

static void test_dropout_grace_period(void)
{
    PointerState p;
    pointer_init(&p);
    feed(&p, 1, true, 630.0f, 240.0f);
    feed(&p, 10, false, 0.0f, 0.0f);
    CHECK(p.valid && p.x == 630.0f, "a short dropout should keep the last position");
    feed(&p, 30, false, 0.0f, 0.0f);
    CHECK(!p.valid, "a long dropout should hide the pointer");
    feed(&p, 1, true, 50.0f, 50.0f);
    CHECK(p.valid && p.x == 50.0f, "reacquiring should jump, not slide from the old spot");
}

int main(void)
{
    test_first_sample_jumps_then_smooths();
    test_jitter_is_ignored();
    test_tracks_past_the_edge();
    test_far_off_aim_is_limited();
    test_dropout_grace_period();

    if (s_failures) {
        printf("%d check(s) failed\n", s_failures);
        return EXIT_FAILURE;
    }
    printf("all pointer tests passed\n");
    return EXIT_SUCCESS;
}

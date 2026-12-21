/*
 * test_framegraph.c - the frame-time graph's history: oldest first, wrapping
 * round, and its min, average and max busy time.
 */
#include <math.h>
#include <stdio.h>

#include "core/framegraph.h"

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

static int near(float a, float b)
{
    return fabsf(a - b) < 0.001f;
}

int main(void)
{
    static FrameGraph g;
    FrameGraphStats s = framegraph_stats(&g);
    CHECK(s.min_ms == 0.0f && s.avg_ms == 0.0f && s.max_ms == 0.0f, "empty: all 0");

    framegraph_add(&g, 4.0f, 1.0f); /* busy 5 */
    framegraph_add(&g, 8.0f, 2.0f); /* busy 10 */
    framegraph_add(&g, 2.0f, 1.0f); /* busy 3 */
    CHECK(g.count == 3, "count %d", g.count);
    CHECK(near(framegraph_cpu(&g, 0), 4.0f) && near(framegraph_gpu(&g, 2), 1.0f), "oldest first");
    s = framegraph_stats(&g);
    CHECK(near(s.min_ms, 3.0f) && near(s.max_ms, 10.0f) && near(s.avg_ms, 6.0f),
          "min %.2f avg %.2f max %.2f", s.min_ms, s.avg_ms, s.max_ms);

    /* Past the end: the oldest go, the newest is last. */
    for (int i = 0; i < FRAMEGRAPH_FRAMES; i++)
        framegraph_add(&g, (float)i, 0.5f);
    CHECK(g.count == FRAMEGRAPH_FRAMES, "full: count %d", g.count);
    CHECK(near(framegraph_cpu(&g, 0), 0.0f), "oldest is the first of the new run");
    CHECK(near(framegraph_cpu(&g, FRAMEGRAPH_FRAMES - 1), (float)(FRAMEGRAPH_FRAMES - 1)),
          "newest last");
    s = framegraph_stats(&g);
    CHECK(near(s.min_ms, 0.5f) && near(s.max_ms, (float)FRAMEGRAPH_FRAMES - 0.5f),
          "wrapped min %.2f max %.2f", s.min_ms, s.max_ms);
    CHECK(near(s.avg_ms, (float)(FRAMEGRAPH_FRAMES - 1) / 2.0f + 0.5f), "wrapped avg %.2f",
          s.avg_ms);

    if (s_failures) {
        printf("framegraph: %d failures\n", s_failures);
        return 1;
    }
    printf("framegraph: all tests passed\n");
    return 0;
}

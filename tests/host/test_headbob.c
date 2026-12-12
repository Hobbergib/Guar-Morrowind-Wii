/* Host tests for scene/headbob.c: OpenMW's head bobbing. */
#include <math.h>
#include <stdio.h>

#include "scene/headbob.h"

static int s_failures;

#define CHECK(cond)                                                                  \
    do {                                                                             \
        if (!(cond)) {                                                               \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            s_failures++;                                                            \
        }                                                                            \
    } while (0)

int main(void)
{
    HeadBob b = { 0 };
    float lo = 1e9f, hi = -1e9f, roll = 0.0f;
    /* Running (252, eased to 168) for four seconds on the ground: at 168 of
     * the full 300, 0.56 of 1.5 units up and down and of 0.2 degrees' roll. */
    for (int i = 0; i < 240; i++) {
        headbob_update(&b, 252.0f, true, true, 1.0f / 60.0f, 90.0f, 3.0f, 0.2f);
        if (i > 120) {
            lo = fminf(lo, b.offset);
            hi = fmaxf(hi, b.offset);
            roll = fmaxf(roll, fabsf(b.roll));
        }
    }
    printf("  running: the eye from %.2f to %.2f, rolling %.3f degrees\n", lo, hi,
           roll * 180.0f / 3.14159265f);
    CHECK(b.weight == 1.0f);
    CHECK(lo < -0.8f && lo > -0.86f && hi > 0.8f && hi < 0.86f);
    CHECK(roll * 180.0f / 3.14159265f > 0.10f && roll * 180.0f / 3.14159265f < 0.115f);

    /* In the air, it fades out within a fifth of a second. */
    for (int i = 0; i < 13; i++)
        headbob_update(&b, 252.0f, false, true, 1.0f / 60.0f, 90.0f, 3.0f, 0.2f);
    CHECK(b.weight == 0.0f && b.offset == 0.0f && b.roll == 0.0f);

    /* Standing still: the speed eases to 0, and so does the bobbing. */
    for (int i = 0; i < 120; i++)
        headbob_update(&b, 0.0f, true, true, 1.0f / 60.0f, 90.0f, 3.0f, 0.2f);
    CHECK(fabsf(b.offset) < 0.001f && b.smoothed_speed == 0.0f);

    /* Off: nothing. */
    headbob_update(&b, 252.0f, true, false, 1.0f / 60.0f, 90.0f, 3.0f, 0.2f);
    CHECK(b.offset == 0.0f && b.roll == 0.0f);

    if (s_failures) {
        fprintf(stderr, "headbob: %d checks failed\n", s_failures);
        return 1;
    }
    printf("headbob: all tests passed\n");
    return 0;
}

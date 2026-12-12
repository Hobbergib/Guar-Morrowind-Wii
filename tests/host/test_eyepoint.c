/* Host tests for scene/eyepoint.c: OpenMW's first-person eye. */
#include <math.h>
#include <stdio.h>

#include "scene/eyepoint.h"

static int s_failures;

#define CHECK(cond)                                                                  \
    do {                                                                             \
        if (!(cond)) {                                                               \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            s_failures++;                                                            \
        }                                                                            \
    } while (0)

#define NEAR(a, b) (fabsf((a) - (b)) < 1e-3f)

static const float k_pi = 3.14159265f;

int main(void)
{
    /* The neck 121 up, the eye 5.5 forward and 13.2 above it. */
    EyePoint e = { { 0.0f, 0.0f, 121.0f }, { 0.0f, 5.5f, 134.2f } };
    float o[3];

    /* Facing north, level: as the skeleton has it. */
    eyepoint_offset(&e, 0.0f, 0.0f, o);
    CHECK(NEAR(o[0], 0.0f) && NEAR(o[1], 5.5f) && NEAR(o[2], 134.2f));

    /* Facing east: forward is +x. */
    eyepoint_offset(&e, k_pi / 2.0f, 0.0f, o);
    CHECK(NEAR(o[0], 5.5f) && NEAR(o[1], 0.0f) && NEAR(o[2], 134.2f));

    /* Facing west, the eye's sideways part (right of the body) goes north. */
    EyePoint side = { { 0.0f, 0.0f, 100.0f }, { 2.0f, 0.0f, 110.0f } };
    eyepoint_offset(&side, -k_pi / 2.0f, 0.0f, o);
    CHECK(NEAR(o[0], 0.0f) && NEAR(o[1], 2.0f) && NEAR(o[2], 110.0f));

    /* Looking 60 degrees down, the neck turns 45: the head goes forward
     * and down about it. (5.5, 13.2) turned: forward (5.5 + 13.2) x 0.7071,
     * up (13.2 - 5.5) x 0.7071. */
    eyepoint_offset(&e, 0.0f, -60.0f * k_pi / 180.0f, o);
    CHECK(NEAR(o[1], 13.2229f) && NEAR(o[2], 121.0f + 5.4447f));

    /* Looking 60 degrees up: back about the neck, (5.5 - 13.2) x 0.7071
     * forward and (5.5 + 13.2) x 0.7071 up from it. */
    eyepoint_offset(&e, 0.0f, 60.0f * k_pi / 180.0f, o);
    CHECK(NEAR(o[1], -5.4447f) && NEAR(o[2], 121.0f + 13.2229f));

    /* No neck to turn about (the head is the joint): the eye stays. */
    EyePoint fixed = { { 0.0f, 0.0f, 110.0f }, { 0.0f, 0.0f, 110.0f } };
    eyepoint_offset(&fixed, 1.0f, -1.2f, o);
    CHECK(NEAR(o[0], 0.0f) && NEAR(o[1], 0.0f) && NEAR(o[2], 110.0f));

    if (s_failures) {
        fprintf(stderr, "eyepoint: %d failures\n", s_failures);
        return 1;
    }
    printf("eyepoint: all tests passed\n");
    return 0;
}

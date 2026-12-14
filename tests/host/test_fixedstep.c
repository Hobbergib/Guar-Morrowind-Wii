/* Host tests for physics/fixedstep.c: OpenMW's physics steps a frame
 * (PhysicsTaskScheduler::calculateStepConfig) and where the player is
 * drawn between them. */
#include <math.h>
#include <stdio.h>

#include "physics/fixedstep.h"

static int s_failures;

#define CHECK(cond)                                                                  \
    do {                                                                             \
        if (!(cond)) {                                                               \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            s_failures++;                                                            \
        }                                                                            \
    } while (0)

static int near(float a, float b)
{
    return fabsf(a - b) < 1e-5f;
}

/* Steps as cheap as on a PC: up to 10 a frame. */
static void measured_cheap(FixedStep *f)
{
    for (int i = 0; i < 4; i++) {
        float dt;
        unsigned n = fixedstep_begin(f, FIXEDSTEP_DT, &dt);
        fixedstep_took(f, 0.0001f * (float)n, n);
    }
}

static void test_one_step_at_60(void)
{
    FixedStep f;
    fixedstep_init(&f);
    for (int i = 0; i < 10; i++) {
        float dt;
        CHECK(fixedstep_begin(&f, FIXEDSTEP_DT, &dt) == 1);
        CHECK(near(dt, FIXEDSTEP_DT));
        /* drawn where the last step began: OpenMW is a step behind */
        CHECK(near(fixedstep_blend(&f), 0.0f));
    }
}

static void test_two_steps_at_30_once_timed(void)
{
    FixedStep f;
    fixedstep_init(&f);
    measured_cheap(&f);
    for (int i = 0; i < 10; i++) {
        float dt;
        CHECK(fixedstep_begin(&f, 2.0f * FIXEDSTEP_DT, &dt) == 2);
        CHECK(near(dt, FIXEDSTEP_DT));
    }
}

static void test_longer_steps_until_timed(void)
{
    /* BudgetMeasurement starts at a whole step's time: one step a frame,
     * longer to keep up, until the steps have been timed. */
    FixedStep f;
    fixedstep_init(&f);
    float dt;
    CHECK(fixedstep_begin(&f, 2.0f * FIXEDSTEP_DT, &dt) == 1);
    CHECK(near(dt, FIXEDSTEP_DT)); /* a 30th over 2, but never under a 60th */
    CHECK(fixedstep_begin(&f, 2.0f * FIXEDSTEP_DT, &dt) == 1);
    CHECK(near(dt, 1.5f * FIXEDSTEP_DT));   /* 3 60ths built up, over 2 */
    CHECK(near(fixedstep_blend(&f), 1.0f)); /* up to exactly now */
}

static void test_no_step_between_and_blending(void)
{
    /* 100 frames a second: a step every 0.6 of a frame or so. */
    FixedStep f;
    fixedstep_init(&f);
    measured_cheap(&f);
    float dt;
    unsigned total = 0;
    for (int i = 0; i < 300; i++) {
        unsigned n = fixedstep_begin(&f, 0.01f, &dt);
        CHECK(n <= 1);
        total += n;
        float b = fixedstep_blend(&f);
        CHECK(b >= 0.0f && b <= 1.0f);
    }
    CHECK(total == 180 || total == 179); /* 3 seconds of 60ths */
}

static void test_never_more_than_ten(void)
{
    FixedStep f;
    fixedstep_init(&f);
    measured_cheap(&f);
    float dt;
    CHECK(fixedstep_begin(&f, 0.5f, &dt) == 10); /* half a second: 30 60ths */
    CHECK(dt > FIXEDSTEP_DT);                    /* longer steps, up to now */
    CHECK(near(fixedstep_blend(&f), 1.0f));
}

int main(void)
{
    test_one_step_at_60();
    test_two_steps_at_30_once_timed();
    test_longer_steps_until_timed();
    test_no_step_between_and_blending();
    test_never_more_than_ten();
    if (s_failures) {
        fprintf(stderr, "fixedstep: %d checks failed\n", s_failures);
        return 1;
    }
    printf("fixedstep: all tests passed\n");
    return 0;
}

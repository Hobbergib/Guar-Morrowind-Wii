/* Host tests for physics/movement.c: OpenMW's speeds and jumps for a fresh
 * character (Speed 40, Athletics 5, Acrobatics 5) with Morrowind.esm's
 * settings. */
#include <math.h>
#include <stdio.h>

#include "physics/movement.h"

static int s_failures;

#define CHECK(cond)                                                                  \
    do {                                                                             \
        if (!(cond)) {                                                               \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            s_failures++;                                                            \
        }                                                                            \
    } while (0)

#define NEAR(a, b) (fabsf((a) - (b)) < 0.05f)

static const MoveStats k_fresh = { 40.0f, 5.0f, 5.0f };

static void test_speeds(void)
{
    MoveSettings s;
    movement_defaults(&s);
    CHECK(NEAR(movement_walk_speed(&s, &k_fresh), 140.0f));
    CHECK(NEAR(movement_run_speed(&s, &k_fresh), 252.0f));
    /* (128 + (5/15)^4) x 1.5 x 1.25 + 627.1, over 3 */
    float jump = movement_jump_speed(&s, &k_fresh, true);
    printf("  jump: %.2f units a second\n", jump);
    CHECK(NEAR(jump, 289.07f));
    MoveStats agile = { 40.0f, 5.0f, 80.0f }; /* past 50, three per point */
    CHECK(movement_jump_speed(&s, &agile, true) > jump + 110.0f);

    CHECK(movement_set(&s, "fBaseRunMultiplier", 2.0f));
    CHECK(NEAR(movement_run_speed(&s, &k_fresh), 140.0f * 2.05f));
    CHECK(!movement_set(&s, "fNotASetting", 1.0f));
}

static void test_velocity(void)
{
    MoveSettings s;
    movement_defaults(&s);
    /* Forward, facing +Y (yaw 0): running along +Y. */
    V3 v = movement_velocity(&s, &k_fresh, 1.0f, 0.0f, 0.0f, true, true, false);
    CHECK(NEAR(v.x, 0.0f) && NEAR(v.y, 252.0f) && v.z == 0.0f);
    /* Half pushed: half as fast. Walking: 140. */
    v = movement_velocity(&s, &k_fresh, 0.5f, 0.0f, 0.0f, true, true, false);
    CHECK(NEAR(v.y, 126.0f));
    v = movement_velocity(&s, &k_fresh, 1.0f, 0.0f, 0.0f, false, true, false);
    CHECK(NEAR(v.y, 140.0f));
    /* Strafing right, facing +Y: along +X, three quarters as fast. */
    v = movement_velocity(&s, &k_fresh, 0.0f, 1.0f, 0.0f, true, true, false);
    CHECK(NEAR(v.x, 189.0f) && NEAR(v.y, 0.0f));
    /* Facing +X (yaw 90 degrees clockwise): forward is +X. */
    v = movement_velocity(&s, &k_fresh, 1.0f, 0.0f, 1.5707963f, true, true, false);
    CHECK(NEAR(v.x, 252.0f) && fabsf(v.y) < 0.01f);
    /* The stick barely touched: standing. */
    v = movement_velocity(&s, &k_fresh, 0.02f, 0.0f, 0.0f, true, true, false);
    CHECK(v.x == 0.0f && v.y == 0.0f);
    /* In the air: steering at 0.525 of the speed, no jumping again. */
    v = movement_velocity(&s, &k_fresh, 1.0f, 0.0f, 0.0f, true, false, true);
    CHECK(NEAR(v.y, 252.0f * 0.525f) && v.z == 0.0f);
    /* Jumping standing still: straight up; running: 0.707 of it each way. */
    v = movement_velocity(&s, &k_fresh, 0.0f, 0.0f, 0.0f, true, true, true);
    CHECK(v.x == 0.0f && v.y == 0.0f && NEAR(v.z, 289.07f));
    v = movement_velocity(&s, &k_fresh, 1.0f, 0.0f, 0.0f, true, true, true);
    CHECK(NEAR(v.y, 289.07f * 0.707f) && NEAR(v.z, 289.07f * 0.707f));
}

int main(void)
{
    test_speeds();
    test_velocity();
    if (s_failures) {
        fprintf(stderr, "movement: %d checks failed\n", s_failures);
        return 1;
    }
    printf("movement: all tests passed\n");
    return 0;
}

/*
 * test_swing.c - feeds synthetic accelerometer traces to the swing detector.
 *
 * Traces are built in "world" terms (up, forward, sideways) and rotated into
 * the remote's frame, so the same swing can be checked at different tilts.
 * Real swings are messier; these only pin down the intended behavior.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "input/swing.h"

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

/* Remote pitched up by 'pitch' radians (no roll). World axes expressed in
 * remote space: up, forward (toward the screen), and sideways. */
typedef struct Pose {
    float up[3], fwd[3], side[3];
} Pose;

static Pose pose_pitched(float pitch)
{
    Pose p = {
        .up = { 0.0f, sinf(pitch), cosf(pitch) },
        .fwd = { 0.0f, cosf(pitch), -sinf(pitch) },
        .side = { 1.0f, 0.0f, 0.0f },
    };
    return p;
}

typedef struct Run {
    SwingDetector det;
    Pose pose;
    int events;
    SwingEvent last;
    unsigned seed;
    float noise;
    float dt; /* seconds a frame */
} Run;

static float jitter(Run *r)
{
    if (r->noise == 0.0f)
        return 0.0f;
    r->seed = r->seed * 1103515245u + 12345u;
    return ((float)((r->seed >> 16) & 0x7fff) / 32767.0f * 2.0f - 1.0f) * r->noise;
}

/* Feed 'frames' samples of gravity plus a world-space acceleration. */
static void feed(Run *r, int frames, float up, float fwd, float side)
{
    for (int f = 0; f < frames; f++) {
        float a[3];
        for (int i = 0; i < 3; i++) {
            a[i] = r->pose.up[i] * (1.0f + up) + r->pose.fwd[i] * fwd + r->pose.side[i] * side +
                   jitter(r);
        }
        SwingEvent ev;
        if (swing_update(&r->det, a, r->dt, &ev)) {
            r->events++;
            r->last = ev;
        }
    }
}

static void run_init(Run *r, float pitch)
{
    swing_init(&r->det);
    r->pose = pose_pitched(pitch);
    r->events = 0;
    r->last.type = ATTACK_NONE;
    r->seed = 1;
    r->noise = 0.0f;
    r->dt = 1.0f / 60.0f;
    feed(r, 30, 0, 0, 0); /* hold still so gravity is learned */
}

/* A swing: push for a few frames, then brake. The arc also pulls the
 * remote back toward the wrist a little (negative forward). */
static void slash(Run *r, float g)
{
    feed(r, 3, 0, -0.4f * g, g);
    feed(r, 3, 0, -0.2f * g, -g);
    feed(r, 40, 0, 0, 0);
}
static void chop(Run *r, float g)
{
    feed(r, 3, -g, -0.4f * g, 0);
    feed(r, 3, g, -0.2f * g, 0);
    feed(r, 40, 0, 0, 0);
}
/* A thrust is an upward swing (an uppercut), mirroring the chop. */
static void thrust(Run *r, float g)
{
    feed(r, 3, g, 0.2f * g, 0.1f * g);
    feed(r, 3, -g, -0.2f * g, 0);
    feed(r, 40, 0, 0, 0);
}

static void expect_one(const char *name, Run *r, AttackType type)
{
    CHECK(r->events == 1, "%s: expected 1 event, got %d", name, r->events);
    CHECK(r->last.type == type, "%s: expected %s, got %s", name, attack_type_name(type),
          attack_type_name(r->last.type));
}

static void test_basic_swings(void)
{
    const float pitches[] = { 0.0f, 0.5f, -0.5f, 1.45f /* nearly straight up */ };
    for (unsigned i = 0; i < sizeof(pitches) / sizeof(pitches[0]); i++) {
        char name[64];
        Run r;

        run_init(&r, pitches[i]);
        slash(&r, 2.5f);
        snprintf(name, sizeof name, "slash pitch %.2f", pitches[i]);
        expect_one(name, &r, ATTACK_SLASH);

        run_init(&r, pitches[i]);
        chop(&r, 2.5f);
        snprintf(name, sizeof name, "chop pitch %.2f", pitches[i]);
        expect_one(name, &r, ATTACK_CHOP);

        run_init(&r, pitches[i]);
        thrust(&r, 2.5f);
        snprintf(name, sizeof name, "thrust pitch %.2f", pitches[i]);
        expect_one(name, &r, ATTACK_THRUST);
    }
}

static void test_slash_sides(void)
{
    Run r;
    run_init(&r, 0.0f);
    slash(&r, 2.5f);
    int first = r.last.side;
    run_init(&r, 0.0f);
    slash(&r, -2.5f);
    CHECK(first != 0 && r.last.side == -first,
          "opposite slashes should report opposite sides (%d, %d)", first, r.last.side);
}

static void test_ignores_jitter(void)
{
    Run r;
    run_init(&r, 0.3f);
    r.noise = 0.25f;
    feed(&r, 600, 0, 0, 0);
    CHECK(r.events == 0, "hand jitter produced %d swings", r.events);

    /* Slow, deliberate movement (aiming, turning) is not a swing either. */
    feed(&r, 60, 0, 0.6f, 0.4f);
    CHECK(r.events == 0, "slow movement produced %d swings", r.events);
}

static void test_repeated_swings(void)
{
    Run r;
    run_init(&r, 0.0f);
    slash(&r, 2.5f);
    chop(&r, 2.5f);
    slash(&r, -2.5f);
    CHECK(r.events == 3, "three swings in a row gave %d events", r.events);
}

static void test_strength(void)
{
    Run r;
    run_init(&r, 0.0f);
    slash(&r, 1.6f);
    float weak = r.last.strength;
    run_init(&r, 0.0f);
    slash(&r, 3.5f);
    float strong = r.last.strength;
    CHECK(weak > 0.0f && weak < 0.5f, "gentle swing strength %.2f", weak);
    CHECK(strong == 1.0f, "hard swing strength %.2f", strong);
}

static void test_pointer_hold(void)
{
    Run r;
    run_init(&r, 0.0f);
    CHECK(!swing_holds_pointer(&r.det), "idle detector holds the pointer");
    feed(&r, 2, 0, 0, 2.5f);
    CHECK(swing_holds_pointer(&r.det), "pointer not held mid-swing");
    feed(&r, 3, 0, 0, -2.5f);
    feed(&r, 60, 0, 0, 0);
    CHECK(!swing_holds_pointer(&r.det), "pointer still held after settling");

    /* Waving the remote around keeps the swing cooldown going, but the
     * pointer is only held briefly after each swing. */
    run_init(&r, 0.0f);
    feed(&r, 2, 0, 0, 2.5f);
    feed(&r, 3, 0, 0, -2.5f);
    int held = 0;
    for (int i = 0; i < 40; i++) {
        feed(&r, 1, 0, 0, (i & 1) ? 0.8f : -0.8f); /* never calm enough to settle */
        held += swing_holds_pointer(&r.det);
    }
    CHECK(held * 1000.0f / 60.0f <= swing_tuning()->pointer_hold + 1000.0f / 60.0f,
          "pointer held %d of 40 frames while waving", held);
}

static void test_gentle_swings_do_not_count(void)
{
    Run r;
    const char *names[] = { "slash", "chop", "thrust" };
    void (*swings[])(Run *, float) = { slash, chop, thrust };
    for (int i = 0; i < 3; i++) {
        run_init(&r, 0.2f);
        swings[i](&r, 1.1f);
        CHECK(r.events == 0, "a gentle %s below the swing threshold gave %d events", names[i],
              r.events);
    }
}

static void test_pushes_toward_the_screen_are_ignored(void)
{
    /* Pulling back, stopping, and pushing forward look alike without
     * MotionPlus, so none of them is an attack. */
    const float pitches[] = { 0.0f, 0.5f, -0.5f };
    for (unsigned i = 0; i < sizeof(pitches) / sizeof(pitches[0]); i++) {
        Run r;
        run_init(&r, pitches[i]);
        r.noise = 0.1f;
        feed(&r, 4, 0, -2.5f, 0.1f); /* pull back */
        feed(&r, 4, 0, 2.5f, 0.0f);  /* stop just as hard */
        feed(&r, 40, 0, 0, 0);
        feed(&r, 4, 0, 3.0f, 0.2f);  /* push forward */
        feed(&r, 4, 0, -3.0f, 0.0f); /* and stop */
        feed(&r, 40, 0, 0, 0);
        CHECK(r.events == 0, "pitch %.2f: pushes toward and away from the screen gave %d events",
              pitches[i], r.events);
    }
}

static void test_hard_slash_stays_a_slash(void)
{
    /* A forceful slash also moves the remote forward a lot. On hardware that
     * came out as a thrust when forward pushes counted. */
    Run r;
    run_init(&r, 0.1f);
    feed(&r, 3, 0.3f, 3.0f, 2.6f); /* more forward than sideways at first */
    feed(&r, 3, 0, -1.5f, -3.0f);
    feed(&r, 40, 0, 0, 0);
    expect_one("hard slash", &r, ATTACK_SLASH);
}

static void test_thrust_reports_upward(void)
{
    Run r;
    run_init(&r, 0.0f);
    thrust(&r, 2.5f);
    expect_one("upward thrust", &r, ATTACK_THRUST);
    CHECK(r.last.up > 1.5f, "an upward thrust should report positive up (%.2f)", r.last.up);
}

static void test_event_reports_direction(void)
{
    Run r;
    run_init(&r, 0.0f);
    chop(&r, 2.5f);
    CHECK(r.last.up < -1.5f, "a downward chop should report negative up (%.2f)", r.last.up);
    run_init(&r, 0.0f);
    slash(&r, 2.5f);
    CHECK(r.last.sideways > 1.5f || r.last.sideways < -1.5f, "slash sideways %.2f",
          r.last.sideways);
}

static void test_button_attack_direction(void)
{
    CHECK(attack_type_from_movement(0.0f, 0.0f) == ATTACK_CHOP, "standing still should chop");
    CHECK(attack_type_from_movement(0.1f, -0.1f) == ATTACK_CHOP, "stick drift should still chop");
    CHECK(attack_type_from_movement(0.0f, 1.0f) == ATTACK_THRUST, "moving forward should thrust");
    CHECK(attack_type_from_movement(0.2f, -0.8f) == ATTACK_THRUST, "backing up should thrust");
    CHECK(attack_type_from_movement(-1.0f, 0.3f) == ATTACK_SLASH, "strafing should slash");
}

/* At 30 fps a swing is half as many samples, and the cooldown lasts as long
 * in time: a second swing a quarter of a second after the first counts at
 * either rate, one a tenth of a second after doesn't. */
static void test_same_at_any_frame_rate(void)
{
    for (int rate = 60; rate >= 30; rate -= 30) {
        Run r;
        run_init(&r, 0.0f);
        r.dt = 1.0f / (float)rate;
        int frames = rate == 60 ? 2 : 1;
        feed(&r, frames, 0, -1.0f, 2.5f);
        feed(&r, frames, 0, -0.5f, -2.5f);
        CHECK(r.events == 1 && r.last.type == ATTACK_SLASH, "%d fps: slash not seen", rate);
        feed(&r, rate / 10, 0, 0, 0); /* a tenth of a second, still */
        feed(&r, frames, 0, -1.0f, 2.5f);
        feed(&r, frames, 0, -0.5f, -2.5f);
        CHECK(r.events == 1, "%d fps: a swing during the cooldown counted", rate);
        feed(&r, rate / 4, 0, 0, 0); /* a quarter of a second more */
        feed(&r, frames, 0, -1.0f, 2.5f);
        feed(&r, frames, 0, -0.5f, -2.5f);
        CHECK(r.events == 2, "%d fps: the swing after the cooldown didn't count (%d)", rate,
              r.events);
    }
}

int main(void)
{
    test_basic_swings();
    test_same_at_any_frame_rate();
    test_slash_sides();
    test_ignores_jitter();
    test_repeated_swings();
    test_strength();
    test_pointer_hold();
    test_button_attack_direction();
    test_gentle_swings_do_not_count();
    test_pushes_toward_the_screen_are_ignored();
    test_hard_slash_stays_a_slash();
    test_thrust_reports_upward();
    test_event_reports_direction();

    if (s_failures) {
        printf("%d check(s) failed\n", s_failures);
        return EXIT_FAILURE;
    }
    printf("all swing tests passed\n");
    return EXIT_SUCCESS;
}

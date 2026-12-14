/*
 * test_animkeys.c - keyframe animations a model plays by itself
 * (scene/animkeys.c): OpenMW's ControllerFunction and ValueInterpolator,
 * the same cases as tools/converter/tests/test_anim.py, a pose put into a
 * skeleton, an actor's group (its looping time and its movement root), and
 * damaged sections refused.
 */
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "scene/animkeys.h"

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

#define NEAR(a, b) (fabsf((float)(a) - (float)(b)) < 1e-4f)

/* A section in this machine's byte order: two tracks. Track 0 moves bone
 * 1: translation keys sliding 100 along x and back over two seconds
 * (linear), cycling. Track 1 moves bone 2: a rotation from none to 90
 * degrees about z over one second (spherical), and a scale stepping from 1
 * to 2 (step keys), reversing; its translation keeps the bone's own. */
typedef struct Section {
    AnimHeader header;
    AnimTrack tracks[2];
    float keys[64];
} Section;

static void make(Section *s)
{
    memset(s, 0, sizeof *s);
    s->header.track_count = 2;
    s->header.tracks_offset = (uint32_t)offsetof(Section, tracks);
    s->header.keys_offset = (uint32_t)offsetof(Section, keys);
    s->header.float_count = 64;
    float *k = s->keys;
    int n = 0;

    AnimTrack *t = &s->tracks[0];
    t->bone = 1;
    t->mode = ANIMKEYS_CYCLE;
    t->frequency = 1.0f;
    t->start = 0.0f;
    t->stop = 2.0f;
    t->rest_rotation[0] = t->rest_rotation[4] = t->rest_rotation[8] = 1.0f;
    t->rest_scale = 1.0f;
    t->channels[ANIMKEYS_TRANSLATION] = (AnimChannel){ 3, ANIMKEYS_LINEAR, 0, (uint32_t)n };
    const float slide[] = { 0, 0, 0, 0, 1, 100, 0, 0, 2, 0, 0, 0 };
    memcpy(k + n, slide, sizeof slide);
    n += 12;

    t = &s->tracks[1];
    t->bone = 2;
    t->mode = ANIMKEYS_REVERSE;
    t->frequency = 1.0f;
    t->start = 0.0f;
    t->stop = 1.0f;
    t->rest_rotation[0] = t->rest_rotation[4] = t->rest_rotation[8] = 1.0f;
    t->rest_translation[2] = 7.0f;
    t->rest_scale = 1.0f;
    float half = sqrtf(0.5f);
    t->channels[ANIMKEYS_ROTATION] = (AnimChannel){ 2, ANIMKEYS_LINEAR, 0, (uint32_t)n };
    const float turn[] = { 0, 1, 0, 0, 0, 1, half, 0, 0, half };
    memcpy(k + n, turn, sizeof turn);
    n += 10;
    t->channels[ANIMKEYS_SCALE] = (AnimChannel){ 2, ANIMKEYS_STEP, 0, (uint32_t)n };
    const float grow[] = { 0, 1, 1, 2 };
    memcpy(k + n, grow, sizeof grow);
    n += 4;
}

static AnimTrack timing(uint8_t mode, float start, float stop)
{
    AnimTrack t;
    memset(&t, 0, sizeof t);
    t.mode = mode;
    t.frequency = 1.0f;
    t.start = start;
    t.stop = stop;
    return t;
}

static void test_time(void)
{
    AnimTrack t = timing(ANIMKEYS_CYCLE, 0.0f, 10.0f);
    t.frequency = 2.0f;
    t.phase = 0.5f;
    CHECK(NEAR(animkeys_time(&t, 1.0), 2.5f), "inside the range: the clock");

    t = timing(ANIMKEYS_CYCLE, 1.0f, 3.0f);
    CHECK(NEAR(animkeys_time(&t, 3.5), 1.5f), "cycle wraps");
    CHECK(NEAR(animkeys_time(&t, 0.5), 2.5f), "cycle wraps back before start");

    t = timing(ANIMKEYS_REVERSE, 0.0f, 2.0f);
    CHECK(NEAR(animkeys_time(&t, 2.5), 1.5f), "reverse: odd cycles go back");
    CHECK(NEAR(animkeys_time(&t, 4.5), 0.5f), "reverse: even cycles go forward");
    CHECK(NEAR(animkeys_time(&t, -0.5), 0.5f), "reverse: cycle -1 goes back");

    t = timing(ANIMKEYS_CONSTANT, 0.0f, 2.0f);
    CHECK(animkeys_time(&t, 5.0) == 2.0f, "constant holds the end");
    CHECK(animkeys_time(&t, -1.0) == 0.0f, "constant holds the start");

    t = timing(ANIMKEYS_CYCLE, 1.0f, 1.0f);
    CHECK(animkeys_time(&t, 7.0) == 1.0f, "an empty range stays at its start");
}

static void test_values(void)
{
    /* channels over a pool of keys, as in test_anim.py */
    float pool[32] = {
        0, 0, 2, 10,             /* linear and step: 0 -> 10 over 2 */
        0, 0, 0, 0,  1, 1, 0, 0, /* Hermite, zero tangents: smoothstep */
        0, 0, 1, 1,  1, 1, 1, 1, /* Hermite, tangents 1: a line */
    };
    AnimHeader header = { 0, 0, 0, 0, 32 };
    AnimView view = { &header, NULL, pool, NULL };
    float v;

    AnimChannel linear = { 2, ANIMKEYS_LINEAR, 0, 0 };
    animkeys_value(&view, &linear, 1, 0.5f, &v);
    CHECK(NEAR(v, 2.5f), "linear: %f", v);
    animkeys_value(&view, &linear, 1, -1.0f, &v);
    CHECK(v == 0.0f, "before the first key: its value");
    animkeys_value(&view, &linear, 1, 3.0f, &v);
    CHECK(v == 10.0f, "after the last key: its value");

    AnimChannel step = { 2, ANIMKEYS_STEP, 0, 0 };
    animkeys_value(&view, &step, 1, 1.0f, &v);
    CHECK(v == 0.0f, "step: the first value up to halfway");
    animkeys_value(&view, &step, 1, 1.1f, &v);
    CHECK(v == 10.0f, "step: the next past halfway");

    AnimChannel smooth = { 2, ANIMKEYS_HERMITE, 0, 4 };
    animkeys_value(&view, &smooth, 1, 0.5f, &v);
    CHECK(NEAR(v, 0.5f), "Hermite at the middle: %f", v);
    animkeys_value(&view, &smooth, 1, 0.25f, &v);
    CHECK(NEAR(v, 0.15625f), "Hermite at a quarter: %f", v);
    AnimChannel line = { 2, ANIMKEYS_HERMITE, 0, 12 };
    animkeys_value(&view, &line, 1, 0.25f, &v);
    CHECK(NEAR(v, 0.25f), "Hermite with tangents 1: %f", v);

    float half = sqrtf(0.5f);
    float turns[10] = { 0, 1, 0, 0, 0, 1, -half, 0, 0, -half }; /* the far key negated */
    AnimView qview = { &header, NULL, turns, NULL };
    AnimChannel q = { 2, ANIMKEYS_LINEAR, 0, 0 };
    float out[4];
    animkeys_value(&qview, &q, 4, 0.5f, out);
    float c = cosf(22.5f * (float)M_PI / 180.0f), s = sinf(22.5f * (float)M_PI / 180.0f);
    CHECK(NEAR(fabsf(out[0]), c) && NEAR(fabsf(out[3]), s), "slerp goes the short way: %f %f %f %f",
          out[0], out[1], out[2], out[3]);
}

static void test_pose(void)
{
    Section s;
    make(&s);
    AnimView view;
    CHECK(animkeys_view((const uint8_t *)&s, sizeof s, 3, &view), "a good section is accepted");

    SkinMtx locals[3];
    memset(locals, 0, sizeof locals);
    locals[0][0][3] = 42.0f; /* an unanimated bone keeps what it had */
    animkeys_pose(&view, 1.0, locals);
    CHECK(locals[0][0][3] == 42.0f, "an unanimated bone is left alone");
    CHECK(NEAR(locals[1][0][3], 100.0f) && NEAR(locals[1][0][0], 1.0f),
          "track 0 at 1 s: slid 100 along x (%f)", locals[1][0][3]);
    /* track 1 at 1 s: turned 90 degrees about z (x goes to y), scale 2 */
    CHECK(NEAR(locals[2][1][0], 2.0f) && NEAR(locals[2][0][0], 0.0f),
          "track 1 at 1 s: turned and doubled (%f %f)", locals[2][0][0], locals[2][1][0]);
    CHECK(NEAR(locals[2][2][3], 7.0f), "track 1 keeps its own translation");

    animkeys_pose(&view, 2.5, locals);
    CHECK(NEAR(locals[1][0][3], 50.0f), "track 0 cycles: 2.5 s is 0.5 s (%f)", locals[1][0][3]);
    /* track 1 reverses: 2.5 s is an even cycle, 0.5 s going forward (the
     * step not past halfway, turned 45 degrees) */
    CHECK(NEAR(locals[2][1][0], sqrtf(0.5f)) && NEAR(locals[2][0][0], sqrtf(0.5f)),
          "track 1 at 2.5 s: turned 45, scale 1 (%f %f)", locals[2][0][0], locals[2][1][0]);
    /* 1.25 s is an odd cycle: 0.75 s on the way back, scaled 2, turned 67.5 */
    animkeys_pose(&view, 1.25, locals);
    float c = cosf(67.5f * (float)M_PI / 180.0f), sn = sinf(67.5f * (float)M_PI / 180.0f);
    CHECK(NEAR(locals[2][0][0], 2.0f * c) && NEAR(locals[2][1][0], 2.0f * sn),
          "track 1 at 1.25 s: turned 67.5, scale 2 (%f %f)", locals[2][0][0], locals[2][1][0]);
}

static void test_refused(void)
{
    Section s;
    AnimView view;
    make(&s);
    CHECK(!animkeys_view((const uint8_t *)&s, sizeof s, 2, &view), "a bone not in the skeleton");
    make(&s);
    s.tracks[0].mode = 6;
    CHECK(!animkeys_view((const uint8_t *)&s, sizeof s, 3, &view), "an unknown mode");
    make(&s);
    s.tracks[1].channels[ANIMKEYS_ROTATION].kind = ANIMKEYS_HERMITE;
    CHECK(!animkeys_view((const uint8_t *)&s, sizeof s, 3, &view), "a curved rotation");
    make(&s);
    s.tracks[0].channels[ANIMKEYS_TRANSLATION].count = 20;
    CHECK(!animkeys_view((const uint8_t *)&s, sizeof s, 3, &view), "keys past the pool");
    make(&s);
    s.tracks[0].channels[ANIMKEYS_TRANSLATION].first = 0xFFFFFFF0u;
    CHECK(!animkeys_view((const uint8_t *)&s, sizeof s, 3, &view), "keys far past the pool");
    make(&s);
    s.header.float_count = 1000;
    CHECK(!animkeys_view((const uint8_t *)&s, sizeof s, 3, &view), "a pool past the section");
    make(&s);
    s.header.track_count = 50;
    CHECK(!animkeys_view((const uint8_t *)&s, sizeof s, 3, &view), "tracks past the section");
    make(&s);
    s.header.tracks_offset = 2;
    CHECK(!animkeys_view((const uint8_t *)&s, sizeof s, 3, &view), "misaligned tracks");
    CHECK(!animkeys_view((const uint8_t *)&s, 8, 3, &view), "shorter than its header");
}

/* An actor's section: a group from 1 to 4 that loops from 2 to 3, its
 * movement root bone 1. Track 0 (group-timed) moves bone 1 from (0, 0, 0)
 * at 2 to (10, 20, 30) at 3; track 1 (not group-timed) slides bone 2 along
 * x by the clock, 0 to 100 over a second. */
typedef struct GroupSection {
    AnimHeader header;
    AnimGroup group;
    AnimTrack tracks[2];
    float keys[16];
} GroupSection;

static void make_group(GroupSection *s)
{
    memset(s, 0, sizeof *s);
    s->header.track_count = 2;
    s->header.flags = ANIMKEYS_HAS_GROUP;
    s->header.tracks_offset = (uint32_t)offsetof(GroupSection, tracks);
    s->header.keys_offset = (uint32_t)offsetof(GroupSection, keys);
    s->header.float_count = 16;
    s->group = (AnimGroup){ 1.0f, 4.0f, 2.0f, 3.0f, 1, 0 };
    for (int i = 0; i < 2; i++) {
        AnimTrack *t = &s->tracks[i];
        t->bone = (uint16_t)(i + 1);
        t->mode = ANIMKEYS_CONSTANT;
        t->frequency = 1.0f;
        t->start = 0.0f;
        t->stop = 10.0f;
        t->rest_rotation[0] = t->rest_rotation[4] = t->rest_rotation[8] = 1.0f;
        t->rest_scale = 1.0f;
        t->channels[ANIMKEYS_TRANSLATION] =
            (AnimChannel){ 2, ANIMKEYS_LINEAR, 0, (uint32_t)(8 * i) };
    }
    s->tracks[0].flags = ANIMKEYS_GROUP_TIMED;
    const float keys[] = { 2, 0, 0, 0, 3, 10, 20, 30, 0, 0, 0, 0, 1, 100, 0, 0 };
    memcpy(s->keys, keys, sizeof keys);
}

static void test_group(void)
{
    GroupSection s;
    make_group(&s);
    AnimView view;
    CHECK(animkeys_view((const uint8_t *)&s, sizeof s, 3, &view), "a group's section is accepted");
    CHECK(view.group == &s.group, "the view has the group");

    /* runAnimation: on from the start, then round the loop for ever */
    const AnimGroup *g = &s.group;
    CHECK(NEAR(animkeys_group_time(g, 0.0), 1.0), "the start");
    CHECK(NEAR(animkeys_group_time(g, 1.5), 2.5), "on to the loop");
    CHECK(NEAR(animkeys_group_time(g, 2.0), 2.0), "at the loop stop it's back at the loop start");
    CHECK(NEAR(animkeys_group_time(g, 2.25), 2.25), "round again");
    CHECK(NEAR(animkeys_group_time(g, 100000.5), 2.5), "an hour on, still in the loop");
    AnimGroup held = { 1.0f, 4.0f, 3.0f, 3.0f, ANIMKEYS_NO_BONE, 0 };
    CHECK(NEAR(animkeys_group_time(&held, 5.0), 3.0), "a loop with no length holds");

    SkinMtx locals[3];
    memset(locals, 0, sizeof locals);
    animkeys_pose(&view, 1.5, locals); /* group time 2.5; clock 1.5 */
    CHECK(NEAR(locals[1][0][3], 0) && NEAR(locals[1][1][3], 0),
          "the movement root's sideways translation is reset");
    CHECK(NEAR(locals[1][2][3], 15), "its height is kept (%f)", locals[1][2][3]);
    CHECK(NEAR(locals[2][0][3], 100), "a track not timed by the group runs on the clock (%f)",
          locals[2][0][3]);

    s.group.accum = ANIMKEYS_NO_BONE;
    animkeys_pose(&view, 1.5, locals);
    CHECK(NEAR(locals[1][0][3], 5) && NEAR(locals[1][1][3], 10), "no movement root: all kept");

    make_group(&s);
    s.group.accum = 3;
    CHECK(!animkeys_view((const uint8_t *)&s, sizeof s, 3, &view),
          "a movement root past the bones");
    make_group(&s);
    s.group.loop_start = 3.5f;
    CHECK(!animkeys_view((const uint8_t *)&s, sizeof s, 3, &view),
          "a loop that starts after it stops");
    make_group(&s);
    s.group.loop_stop = NAN;
    CHECK(!animkeys_view((const uint8_t *)&s, sizeof s, 3, &view),
          "a loop stop that isn't a number");
    make_group(&s);
    s.header.tracks_offset = (uint32_t)sizeof(AnimHeader);
    CHECK(!animkeys_view((const uint8_t *)&s, sizeof s, 3, &view), "tracks over the group");
}

int main(void)
{
    test_time();
    test_values();
    test_pose();
    test_group();
    test_refused();
    if (s_failures) {
        printf("test_animkeys: %d failed\n", s_failures);
        return 1;
    }
    printf("test_animkeys: all passed\n");
    return 0;
}

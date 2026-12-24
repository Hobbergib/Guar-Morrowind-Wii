/*
 * test_animset.c - the animations actors share (scene/animset.c): poses,
 * the movement root's way along the ground, and damaged files refused.
 * tools/converter/tests/test_animset.py tests what the converter writes.
 */
#include <stdio.h>

#include "setmaker.h"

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

#define NEAR(a, b) (fabsf((float)(a) - (float)(b)) < 1e-3f)

/* idle: the hand turns a quarter round z in a second, then back; its scale
 * goes from 1 to 2. walkforward: 100 units on in a second. */
static void make(SetFile *f)
{
    maker_begin(f);
    int idle = maker_group(f, "idle", 2.0f, 0.0f, 2.0f, 4.0f, 2.0f);
    maker_group(f, "walkforward", 1.0f, 0.0f, 1.0f, 0.0f, 100.0f);
    GanTrack *hand = &f->tracks[f->groups[idle].first_track + 1];
    hand->turns = 0;
    hand->turn_count = 3;
    const int16_t half = (int16_t)(32767 * 0.70710678f);
    f->turns[0] = (GanTurn){ 0, 32767, 0, 0, 0 };
    f->turns[1] = (GanTurn){ 120, half, 0, 0, half };
    f->turns[2] = (GanTurn){ 240, 32767, 0, 0, 0 };
    f->header.turn_count = 3;
    hand->vectors = f->header.vector_count;
    hand->move_count = 0;
    hand->scale_count = 2;
    f->vectors[f->header.vector_count] = (GanVector){ { 1.0f, 0.0f, 0.0f }, 0, 0 };
    f->vectors[f->header.vector_count + 1] = (GanVector){ { 2.0f, 0.0f, 0.0f }, 240, 0 };
    f->header.vector_count += 2;
}

static void test_pose(void)
{
    printf("poses\n");
    static SetFile f;
    make(&f);
    AnimSet set;
    CHECK(animset_parse(&set, (const uint8_t *)&f, sizeof f), "a good set was refused");
    CHECK(animset_group(&set, ANIM_IDLE) && animset_group(&set, ANIM_WALK_FORWARD) &&
              !animset_group(&set, ANIM_IDLE2) && !animset_group(&set, ANIM_GROUPS),
          "which groups it has is wrong");
    /* A model of three bones: one the set doesn't move, the hand, the root. */
    const uint16_t map[3] = { ANIMSET_NO_BONE, 1, 0 };
    SkinMtx locals[3];
    memset(locals, 0, sizeof locals);
    locals[0][0][0] = 7.0f;
    animset_pose(&set, ANIM_IDLE, 1.0f, map, 3, locals);
    CHECK(locals[0][0][0] == 7.0f, "a bone the set doesn't move was changed");
    /* A quarter round z at one second, one and a half times as big. */
    CHECK(NEAR(locals[1][0][0], 0.0f) && NEAR(locals[1][1][0], 1.5f) &&
              NEAR(locals[1][0][1], -1.5f) && NEAR(locals[1][2][2], 1.5f),
          "the hand's turn is wrong: %f %f %f", locals[1][0][0], locals[1][1][0], locals[1][2][2]);
    CHECK(NEAR(locals[1][0][3], 10.0f), "the hand left its own place: %f", locals[1][0][3]);
    /* The root's place along the ground isn't in the pose; its height is. */
    CHECK(locals[2][0][3] == 0.0f && locals[2][1][3] == 0.0f && NEAR(locals[2][2][3], 60.0f),
          "the movement root moved in the pose");
    float at[2];
    animset_root(&set, ANIM_IDLE, 1.0f, at);
    CHECK(NEAR(at[0], 2.0f) && NEAR(at[1], 1.0f), "the root is at %f %f", at[0], at[1]);
    /* Between keys, and past the last. */
    animset_pose(&set, ANIM_IDLE, 0.5f, map, 3, locals);
    float angle = atan2f(locals[1][1][0], locals[1][0][0]) * 57.29578f;
    CHECK(fabsf(angle - 45.0f) < 0.5f, "half way to a quarter turn is %f degrees", angle);
    animset_pose(&set, ANIM_IDLE, 9.0f, map, 3, locals);
    CHECK(NEAR(locals[1][0][0], 2.0f), "past the end it isn't the last key: %f", locals[1][0][0]);
}

static void refused(void (*damage)(SetFile *f), const char *what)
{
    static SetFile f;
    make(&f);
    damage(&f);
    AnimSet set;
    CHECK(!animset_parse(&set, (const uint8_t *)&f, sizeof f), "%s was accepted", what);
    CHECK(!set.header, "%s left the set pointing somewhere", what);
}

static void bad_magic(SetFile *f)
{
    f->header.magic[0] = 'X';
}
static void bad_version(SetFile *f)
{
    f->header.version = 9;
}
static void bad_bones(SetFile *f)
{
    f->header.bone_count = 200;
}
static void bad_root(SetFile *f)
{
    f->header.root = 2;
}
static void bad_groups(SetFile *f)
{
    f->header.groups_offset = sizeof *f;
}
static void bad_offset(SetFile *f)
{
    f->header.turns_offset += 2;
}
static void bad_keys(SetFile *f)
{
    f->header.vector_count = 0x7FFFFFFF;
}
static void bad_first(SetFile *f)
{
    f->tracks[1].turns = 2;
}
static void bad_wrap(SetFile *f)
{
    f->tracks[0].vectors = 0xFFFFFFFF;
}
static void bad_order(SetFile *f)
{
    f->turns[1].tick = 240;
}
static void bad_loop(SetFile *f)
{
    f->groups[0].loop_stop = 3.0f;
}
static void bad_nan(SetFile *f)
{
    f->groups[0].loop_start = NAN;
}
static void bad_name(SetFile *f)
{
    f->groups[1].name = 5000;
}
static void bad_track(SetFile *f)
{
    f->groups[1].first_track = 0;
}
static void bad_end(SetFile *f)
{
    f->header.names_size -= 1;
}

static void test_refused(void)
{
    printf("damaged files\n");
    refused(bad_magic, "another kind of file");
    refused(bad_version, "another version");
    refused(bad_bones, "too many bones");
    refused(bad_root, "a movement root past the bones");
    refused(bad_groups, "groups outside the file");
    refused(bad_offset, "a table off its boundary");
    refused(bad_keys, "more keys than the file has room for");
    refused(bad_first, "a track past the rotation keys");
    refused(bad_wrap, "a track whose keys wrap round");
    refused(bad_order, "keys out of order");
    refused(bad_loop, "a loop past the group's end");
    refused(bad_nan, "a time that isn't a number");
    refused(bad_name, "a name outside the names");
    refused(bad_track, "a group with another's tracks");
    refused(bad_end, "names without an end");
    AnimSet set;
    static SetFile f;
    make(&f);
    CHECK(!animset_parse(&set, (const uint8_t *)&f, 40), "a file shorter than its header");
}

int main(void)
{
    test_pose();
    test_refused();
    if (s_failures) {
        printf("%d failure(s)\n", s_failures);
        return 1;
    }
    printf("ok\n");
    return 0;
}

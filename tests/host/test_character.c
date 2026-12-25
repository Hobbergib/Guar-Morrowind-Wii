/*
 * test_character.c - an actor's place in its animations (scene/animplay.c:
 * OpenMW's play and runAnimation) and what it plays for what it does
 * (scene/character.c: OpenMW's CharacterController).
 */
#include <stdio.h>

#include "scene/character.h"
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

#define NEAR(a, b) (fabsf((float)(a) - (float)(b)) < 2e-2f)

static SetFile s_file;
static AnimSet s_set;

/* idle sways 2 units right in 4 s; idle2 lasts 3 s, idle3 1 s; the walks
 * go 100 units a second; walkback loops from 0.5 to 1.5 of 2 s. */
static void make(bool swims)
{
    maker_begin(&s_file);
    maker_group(&s_file, "idle", 4.0f, 0.0f, 4.0f, 2.0f, 0.0f);
    maker_group(&s_file, "idle2", 3.0f, 0.0f, 3.0f, 0.0f, 0.0f);
    maker_group(&s_file, "idle3", 1.0f, 0.0f, 1.0f, 0.0f, 0.0f);
    maker_group(&s_file, "walkforward", 1.0f, 0.0f, 1.0f, 0.0f, 100.0f);
    maker_group(&s_file, "walkback", 2.0f, 0.5f, 1.5f, 0.0f, -200.0f);
    maker_group(&s_file, "walkleft", 1.0f, 0.0f, 1.0f, -100.0f, 0.0f);
    maker_group(&s_file, "turnleft", 1.0f, 0.0f, 1.0f, 0.0f, 0.0f);
    maker_group(&s_file, "turnright", 1.0f, 0.0f, 1.0f, 0.0f, 0.0f);
    if (swims) {
        maker_group(&s_file, "idleswim", 2.0f, 0.0f, 2.0f, 0.0f, 0.0f);
        maker_group(&s_file, "swimwalkforward", 1.0f, 0.0f, 1.0f, 0.0f, 50.0f);
    }
    CHECK(animset_parse(&s_set, (const uint8_t *)&s_file, sizeof s_file), "the test's set");
}

static void test_play(void)
{
    printf("playing a group\n");
    make(false);
    AnimPlay p;
    float moved[2] = { 0, 0 };
    CHECK(!animplay_start(&p, &s_set, ANIM_IDLE9, 0.0f, 0) && !p.playing, "a group it hasn't got");
    animplay_run(&p, &s_set, 1.0f, moved); /* nothing to run */

    /* Once: it stops at its stop. */
    CHECK(animplay_start(&p, &s_set, ANIM_IDLE3, 0.0f, 0), "idle3");
    animplay_run(&p, &s_set, 0.75f, moved);
    CHECK(p.playing && NEAR(p.time, 0.75f), "at %f", p.time);
    animplay_run(&p, &s_set, 0.75f, moved);
    CHECK(!p.playing && NEAR(p.time, 1.0f), "it ended at %f", p.time);
    CHECK(NEAR(animplay_completion(&p, &s_set), 1.0f), "its completion");

    /* Two more rounds of a loop inside it, then on to its stop, however it's
     * cut into steps; the root's way adds up over them. */
    for (int cut = 1; cut <= 7; cut++) {
        moved[0] = moved[1] = 0.0f;
        animplay_start(&p, &s_set, ANIM_WALK_BACK, 0.0f, 2);
        for (int i = 0; i < cut; i++)
            animplay_run(&p, &s_set, 3.25f / (float)cut, moved);
        CHECK(p.playing && p.loops == 0 && NEAR(p.time, 1.25f), "%d steps: at %f, %u loops left",
              cut, p.time, (unsigned)p.loops);
        CHECK(NEAR(moved[1], -325.0f), "%d steps: moved %f", cut, moved[1]);
    }
    animplay_run(&p, &s_set, 5.0f, moved);
    CHECK(!p.playing && NEAR(p.time, 2.0f), "past its last round it ends: %f", p.time);

    /* For ever, at a speed. */
    animplay_start(&p, &s_set, ANIM_WALK_FORWARD, 0.0f, ANIMPLAY_FOREVER);
    p.speed = 2.0f;
    moved[1] = 0.0f;
    for (int i = 0; i < 600; i++)
        animplay_run(&p, &s_set, 1.0f / 60.0f, moved);
    CHECK(p.playing && fabsf(moved[1] - 2000.0f) < 0.5f, "ten seconds at 2x moved %f", moved[1]);

    /* From part of the way; from its very end a loop starts it again. */
    animplay_start(&p, &s_set, ANIM_WALK_FORWARD, 0.25f, ANIMPLAY_FOREVER);
    CHECK(NEAR(p.time, 0.25f), "from a quarter: %f", p.time);
    animplay_start(&p, &s_set, ANIM_WALK_FORWARD, 1.0f, 1);
    CHECK(p.playing && p.time == 0.0f && p.loops == 0, "from its end: %f", p.time);
}

static const CharacterKind k_person = {
    .biped = true, .walk = 150, .swim = 80, .stride = 1, .fall = 0.6f
};

/* getCurrentSpeed, on the ground. */
static float went(const Character *c, const CharacterKind *k)
{
    return character_max_speed(c, k, c->run, false, true) * character_effort(c);
}

static CharacterMove step(Character *c, const CharacterKind *k, CharacterAsk ask, bool water,
                          float dt, float v[2])
{
    character_step(c, &s_set, k, &ask, water, true, dt, v);
    return (CharacterMove)c->move;
}

static void test_walk(void)
{
    printf("walking\n");
    make(false);
    Character c;
    float v[2];
    character_init(&c, &s_set);
    CHECK(c.play.group == ANIM_IDLE && c.play.playing, "it doesn't start in its idle");
    /* The idle's own sway moves it. */
    step(&c, &k_person, (CharacterAsk){ 0 }, false, 0.1f, v);
    CHECK(NEAR(v[0], 0.5f) && NEAR(v[1], 0.0f), "the idle sways it %f %f", v[0], v[1]);

    /* The cycle goes 100 a second by itself: at 1.5 times for its speed. */
    CHECK(step(&c, &k_person, (CharacterAsk){ .forward = 1 }, false, 0.1f, v) ==
                  CHARACTER_FORWARD &&
              c.play.group == ANIM_WALK_FORWARD,
          "forward doesn't walk");
    CHECK(NEAR(c.play.speed, 1.5f) && NEAR(v[1], 150.0f) && NEAR(v[0], 0.0f),
          "at %f, %f %f a second", c.play.speed, v[0], v[1]);
    CHECK(NEAR(went(&c, &k_person), 150.0f), "its speed");
    /* Slowing down near where it goes. */
    step(&c, &k_person, (CharacterAsk){ .forward = 0.7f }, false, 0.1f, v);
    CHECK(NEAR(v[1], 105.0f), "slower: %f", v[1]);
    /* Diagonally: the forward cycle, turned. */
    step(&c, &k_person, (CharacterAsk){ .side = -1, .forward = 1 }, false, 0.1f, v);
    CHECK(c.move == CHARACTER_FORWARD && NEAR(v[0], -106.07f) && NEAR(v[1], 106.07f),
          "left and forward: %f %f", v[0], v[1]);
    /* Sideways at three quarters, with its own cycle; back with its own. */
    step(&c, &k_person, (CharacterAsk){ .side = -1 }, false, 0.1f, v);
    CHECK(c.move == CHARACTER_LEFT && NEAR(v[0], -112.5f) && NEAR(v[1], 0.0f), "left: %f %f", v[0],
          v[1]);
    step(&c, &k_person, (CharacterAsk){ .forward = -1 }, false, 0.1f, v);
    CHECK(c.move == CHARACTER_BACK && NEAR(v[1], -150.0f), "back: %f %f", v[0], v[1]);
    /* Without a cycle for that way it can't go (the idle's sway, turned). */
    step(&c, &k_person, (CharacterAsk){ .side = 1 }, false, 0.1f, v);
    CHECK(c.move == CHARACTER_STILL && c.play.group == ANIM_IDLE && fabsf(v[0]) < 1.0f,
          "right without a cycle: %f %f", v[0], v[1]);
    /* Stopping: its idle from the start. */
    step(&c, &k_person, (CharacterAsk){ .forward = 1 }, false, 0.1f, v);
    step(&c, &k_person, (CharacterAsk){ 0 }, false, 0.1f, v);
    CHECK(c.play.group == ANIM_IDLE && NEAR(c.play.time, 0.1f), "stopped at %f", c.play.time);
    CHECK(went(&c, &k_person) == 0.0f, "stopped, it has a speed");

    /* Ten times the cycle at most, but still as fast as it should go. */
    CharacterKind fast = k_person;
    fast.walk = 3000.0f;
    step(&c, &fast, (CharacterAsk){ .forward = 1 }, false, 0.1f, v);
    CHECK(c.play.speed == 10.0f && fabsf(v[1] - 3000.0f) < 1.0f, "fast: %f at %f", v[1],
          c.play.speed);
    /* The race's weight makes strides longer. */
    CharacterKind heavy = k_person;
    heavy.stride = 1.1f;
    step(&c, &heavy, (CharacterAsk){ .forward = 1 }, false, 0.1f, v);
    CHECK(NEAR(v[1], 165.0f), "a longer stride: %f", v[1]);
}

static void test_turn(void)
{
    printf("turning on the spot\n");
    make(false);
    Character c;
    float v[2];
    character_init(&c, &s_set);
    step(&c, &k_person, (CharacterAsk){ .turn = 0.1f }, false, 0.1f, v);
    CHECK(c.play.group == ANIM_TURN_RIGHT && NEAR(c.play.speed, 1.0f / (float)M_PI),
          "right: group %d at %f", c.play.group, c.play.speed);
    step(&c, &k_person, (CharacterAsk){ .turn = -1.5f }, false, 0.1f, v);
    CHECK(c.play.group == ANIM_TURN_LEFT && c.play.speed == 1.5f, "left at %f", c.play.speed);
    /* It goes on for a moment after the last turn. */
    step(&c, &k_person, (CharacterAsk){ 0 }, false, 0.02f, v);
    CHECK(c.play.group == ANIM_TURN_LEFT, "it stopped turning at once");
    step(&c, &k_person, (CharacterAsk){ 0 }, false, 0.04f, v);
    CHECK(c.play.group == ANIM_IDLE, "it's still turning");
    /* On four legs it just turns. */
    CharacterKind beast = k_person;
    beast.biped = false;
    step(&c, &beast, (CharacterAsk){ .turn = 0.1f }, false, 0.1f, v);
    CHECK(c.play.group == ANIM_IDLE, "a beast plays a turn");
}

static void test_idles(void)
{
    printf("random idles\n");
    make(true);
    Character c;
    float v[2];
    character_init(&c, &s_set);
    CHECK(!character_play_idle(&c, &s_set, ANIM_IDLE9), "an idle it hasn't got");
    step(&c, &k_person, (CharacterAsk){ 0 }, false, 0.1f, v);
    CHECK(character_play_idle(&c, &s_set, ANIM_IDLE3) && c.play.group == ANIM_IDLE3, "idle3");
    int steps = 0;
    while (character_idles(&c, ANIM_IDLE3) && steps < 100) {
        step(&c, &k_person, (CharacterAsk){ 0 }, false, 0.1f, v);
        steps++;
    }
    CHECK(steps == 10 || steps == 11, "a second of idle took %d tenths", steps);
    step(&c, &k_person, (CharacterAsk){ 0 }, false, 0.1f, v);
    CHECK(c.play.group == ANIM_IDLE && NEAR(c.play.time, 0.1f), "then its idle, from the start");
    /* Asked for while it plays, the same goes on; another waits for its end. */
    character_play_idle(&c, &s_set, ANIM_IDLE3);
    step(&c, &k_person, (CharacterAsk){ 0 }, false, 0.5f, v);
    character_play_idle(&c, &s_set, ANIM_IDLE3);
    CHECK(c.play.group == ANIM_IDLE3 && NEAR(c.play.time, 0.5f), "again: at %f", c.play.time);
    character_play_idle(&c, &s_set, ANIM_IDLE2);
    CHECK(character_idles(&c, ANIM_IDLE3), "idle2 cut it short");
    step(&c, &k_person, (CharacterAsk){ 0 }, false, 0.6f, v);
    step(&c, &k_person, (CharacterAsk){ 0 }, false, 0.1f, v);
    CHECK(character_idles(&c, ANIM_IDLE2) && NEAR(c.play.time, 0.1f), "idle2 didn't come after it");
    /* Moving puts it out. */
    character_play_idle(&c, &s_set, ANIM_IDLE3);
    step(&c, &k_person, (CharacterAsk){ .forward = 1 }, false, 0.1f, v);
    CHECK(!character_idles(&c, ANIM_IDLE2), "it idles as it walks");
    /* In water its swimming idle shows, the random one going on unseen. */
    step(&c, &k_person, (CharacterAsk){ 0 }, false, 0.1f, v);
    character_play_idle(&c, &s_set, ANIM_IDLE2);
    step(&c, &k_person, (CharacterAsk){ 0 }, true, 1.0f, v);
    CHECK(c.play.group == ANIM_IDLE_SWIM && character_idles(&c, ANIM_IDLE2), "in water: %d",
          c.play.group);
    step(&c, &k_person, (CharacterAsk){ 0 }, false, 0.5f, v);
    CHECK(c.play.group == ANIM_IDLE2 && NEAR(c.play.time, 1.5f), "out again: %f", c.play.time);
    /* Without a swimming idle, OpenMW's own idle puts the random one out. */
    make(false);
    character_init(&c, &s_set);
    step(&c, &k_person, (CharacterAsk){ 0 }, true, 0.1f, v);
    character_play_idle(&c, &s_set, ANIM_IDLE2);
    step(&c, &k_person, (CharacterAsk){ 0 }, true, 0.1f, v);
    CHECK(c.play.group == ANIM_IDLE && !character_idles(&c, ANIM_IDLE2), "in water without one");
}

static void test_water(void)
{
    printf("swimming, creatures and falling\n");
    make(true);
    Character c;
    float v[2];
    character_init(&c, &s_set);
    step(&c, &k_person, (CharacterAsk){ .forward = 1 }, true, 0.1f, v);
    CHECK(c.play.group == ANIM_SWIM_FORWARD && NEAR(v[1], 80.0f) && NEAR(c.play.speed, 1.6f),
          "a person swims %f at %f", v[1], c.play.speed);
    /* Without swimming cycles it walks in water, going on where it was; a
     * creature's isn't sped up (the game's own habit). */
    make(false);
    character_init(&c, &s_set);
    step(&c, &k_person, (CharacterAsk){ .forward = 1 }, false, 0.2f, v);
    float was = c.play.time;
    step(&c, &k_person, (CharacterAsk){ .forward = 1 }, true, 0.1f, v);
    CHECK(c.play.group == ANIM_WALK_FORWARD && NEAR(c.play.time, was + 0.08f),
          "into the water at %f from %f", c.play.time, was);
    CharacterKind beast = k_person;
    beast.creature = true;
    beast.biped = false;
    character_init(&c, &s_set);
    step(&c, &beast, (CharacterAsk){ .forward = 1 }, true, 0.1f, v);
    CHECK(c.play.speed == 1.0f && NEAR(v[1], 100.0f), "a creature wades %f at %f", v[1],
          c.play.speed);
    step(&c, &beast, (CharacterAsk){ .forward = 1 }, false, 0.1f, v);
    CHECK(NEAR(v[1], 150.0f), "and walks %f", v[1]);
    /* Falling: no walking, but on the way it was going, at part of its speed. */
    CharacterAsk on = { .forward = 1 };
    character_step(&c, &s_set, &beast, &on, false, false, 0.1f, v);
    CHECK(c.move == CHARACTER_STILL && NEAR(v[1], 90.0f), "falling: %f", v[1]);
    /* A flier isn't falling. */
    beast.flies = true;
    beast.fly = 200.0f;
    character_step(&c, &s_set, &beast, &on, false, false, 0.1f, v);
    CHECK(c.move == CHARACTER_FORWARD && NEAR(v[1], 200.0f), "flying: %f", v[1]);
}

/* One that follows runs when it falls behind. */
static void test_run(void)
{
    printf("running\n");
    make(true);
    maker_group(&s_file, "runforward", 1.0f, 0.0f, 1.0f, 0.0f, 250.0f);
    CHECK(animset_parse(&s_set, (const uint8_t *)&s_file, sizeof s_file), "the set");
    const CharacterAsk on = { .forward = 1, .run = true }, walk = { .forward = 1 };
    CharacterKind person = k_person;
    person.run = 300.0f;
    Character c;
    float v[2];
    character_init(&c, &s_set);
    /* As in OpenMW it's only faster from its second step on. */
    step(&c, &person, on, false, 0.1f, v);
    CHECK(c.play.group == ANIM_RUN_FORWARD && NEAR(c.play.speed, 0.6f) && NEAR(v[1], 150.0f),
          "it begins at %f, %f", v[1], c.play.speed);
    step(&c, &person, on, false, 0.1f, v);
    CHECK(NEAR(c.play.speed, 1.2f) && NEAR(v[1], 300.0f), "it runs %f at %f", v[1], c.play.speed);
    CHECK(NEAR(went(&c, &person), 300.0f), "its speed");
    step(&c, &person, walk, false, 0.1f, v);
    CHECK(c.play.group == ANIM_WALK_FORWARD && NEAR(v[1], 150.0f), "then walks %f", v[1]);
    /* Off the ground it's a runner's jump, whatever it did before. */
    character_step(&c, &s_set, &person, &on, false, false, 0.1f, v);
    CHECK(NEAR(v[1], 300.0f * person.fall), "falling, %f", v[1]);
    /* In water twice as fast as it swims, too, with the run on land for want
     * of its own cycle. */
    step(&c, &person, on, true, 0.1f, v);
    step(&c, &person, on, true, 0.1f, v);
    CHECK(c.play.group == ANIM_RUN_FORWARD && NEAR(v[1], 160.0f), "swimming, %f", v[1]);
    maker_group(&s_file, "swimrunforward", 1.0f, 0.0f, 1.0f, 0.0f, 80.0f);
    CHECK(animset_parse(&s_set, (const uint8_t *)&s_file, sizeof s_file), "the set");
    character_init(&c, &s_set);
    step(&c, &person, on, true, 0.1f, v);
    step(&c, &person, on, true, 0.1f, v);
    CHECK(c.play.group == ANIM_SWIM_RUN_FORWARD && NEAR(c.play.speed, 2.0f) && NEAR(v[1], 160.0f),
          "swimming with its own, %f at %f", v[1], c.play.speed);
    /* A creature runs no faster by its Speed, but its cycle is played as if
     * it walked, and takes it farther (the game's own habit). */
    CharacterKind beast = person;
    beast.creature = true;
    beast.run = beast.walk;
    character_init(&c, &s_set);
    step(&c, &beast, on, false, 0.1f, v);
    step(&c, &beast, on, false, 0.1f, v);
    CHECK(c.play.group == ANIM_RUN_FORWARD && NEAR(c.play.speed, 1.5f) && NEAR(v[1], 375.0f),
          "a creature runs %f at %f", v[1], c.play.speed);
    /* Without a cycle for it: it walks, faster. */
    make(false);
    character_init(&c, &s_set);
    step(&c, &person, on, false, 0.1f, v);
    step(&c, &person, on, false, 0.1f, v);
    CHECK(c.play.group == ANIM_WALK_FORWARD && NEAR(c.play.speed, 3.0f) && NEAR(v[1], 300.0f),
          "without a run: %f at %f", v[1], c.play.speed);
    /* A flier doesn't. */
    beast.flies = true;
    beast.fly = 200.0f;
    character_init(&c, &s_set);
    step(&c, &beast, on, false, 0.1f, v);
    step(&c, &beast, on, false, 0.1f, v);
    CHECK(!c.runs && NEAR(v[1], 200.0f), "a flier: %f", v[1]);
}

static void test_no_set(void)
{
    printf("without a set, then with one\n");
    make(false);
    Character c;
    float v[2];
    CHECK(!animset_group(NULL, ANIM_IDLE), "no set has an idle");
    character_init(&c, NULL);
    CHECK(c.play.group == ANIM_GROUPS && !c.play.playing, "it plays %d", c.play.group);
    step(&c, &k_person, (CharacterAsk){ 0 }, false, 0.1f, v);
    CHECK(c.play.group == ANIM_IDLE && c.play.playing, "it doesn't begin its idle");
}

int main(void)
{
    test_no_set();
    test_play();
    test_walk();
    test_turn();
    test_idles();
    test_water();
    test_run();
    if (s_failures) {
        printf("%d failure(s)\n", s_failures);
        return 1;
    }
    printf("ok\n");
    return 0;
}

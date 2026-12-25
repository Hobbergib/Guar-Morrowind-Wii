/* ai/wander.c and ai/pathwalk.c, in a flat world with a small path grid:
 * where an actor goes and doesn't, its idles, how long it keeps on, and what
 * it does when something's in its way. tools/airef walks thousands of
 * actors beside OpenMW's own code; this says what they do. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "ai/sequence.h"
#include "gridmaker.h"

static int s_failures;

#define CHECK(cond)                                                 \
    do {                                                            \
        if (!(cond)) {                                              \
            printf("%s:%d: FAIL: %s\n", __FILE__, __LINE__, #cond); \
            s_failures++;                                           \
        }                                                           \
    } while (0)

#define STEP  (1.0f / 15.0f)
#define SPEED 120.0f

static _Alignas(4) uint8_t s_data[GRID_BYTES];
static PathGrid s_grid;
static Dice s_dice;
static float s_wall; /* nothing gets east of here */

static bool nothing_there(void *ctx, V3 from, V3 to, AiRay ray)
{
    (void)ctx, (void)from, (void)to, (void)ray;
    return false;
}

static bool no_door(void *ctx, V3 at, float yaw, float distance)
{
    (void)ctx, (void)at, (void)yaw, (void)distance;
    return false;
}

static bool no_edge(void *ctx, V3 at)
{
    (void)ctx, (void)at;
    return false;
}

static bool no_one(void *ctx, V3 place, float radius)
{
    (void)ctx, (void)place, (void)radius;
    return false;
}

static uint16_t s_room[16];
static int s_asked; /* times room was asked for */

static uint16_t *room(void *ctx, int places)
{
    (void)ctx;
    CHECK(places <= 16);
    s_asked++;
    return s_room;
}

static const AiWorld k_world = { .grid = &s_grid,
                                 .dice = &s_dice,
                                 .idle_chance = 0.75f,
                                 .activate_distance = 192.0f,
                                 .hours_a_second = 1.0f / 120.0f,
                                 .blocked = nothing_there,
                                 .door = no_door,
                                 .edge = no_edge,
                                 .occupied = no_one,
                                 .wet = no_edge,
                                 .room = room };
static const AiWorld *s_in = &k_world;

static bool in_sight(void *ctx, const AiOther *other)
{
    (void)ctx, (void)other;
    return true;
}

/* A row of four points 400 apart, and one near it on its own. */
static void make_world(void)
{
    const int32_t points[][3] = {
        { 0, 0, 0 }, { 400, 0, 0 }, { 800, 0, 0 }, { 1200, 0, 0 }, { 400, 200, 0 }
    };
    const uint16_t parts[] = { 0, 0, 0, 0, 1 };
    const int links[][8] = { { 1, -1 }, { 0, 2, -1 }, { 1, 3, -1 }, { 2, -1 }, { -1 } };
    uint32_t size = make_grid(s_data, points, parts, 5, links);
    CHECK(pathgrid_open(&s_grid, s_data, size, 0, 0));
    dice_seed(&s_dice, 5);
    s_wall = 1e9f;
}

typedef struct Walker {
    AiSequence ai;
    AiTask task;
    AiBody body;
    float idle_left;
    int idles, evaded;     /* idles begun; steps spent stepping aside */
    float west, east, off; /* how far it has been each way, and off the row */
    bool over;
} Walker;

static void begin(Walker *w, AiPackage package, float x)
{
    *w = (Walker){ .task.what = package };
    w->body = (AiBody){ .position = { x, 0.0f, 0.0f },
                        .half_x = 20.0f,
                        .half_y = 20.0f,
                        .height = 60.0f,
                        .walk_speed = SPEED,
                        .run_speed = SPEED,
                        .agent_height = 60.0f,
                        .agent_reach = 60.0f,
                        .opens_doors = true,
                        .idles = 0x3FC };
    w->west = w->east = x;
    ai_sequence_init(&w->ai, &w->task, 1, &s_dice);
}

/* As scene/actors.c does with its orders, on open ground. */
static void live(Walker *w, float seconds)
{
    for (float t = 0.0f; t < seconds; t += STEP) {
        AiOrders o;
        ai_sequence_step(&w->ai, s_in, &w->body, false, STEP, &o);
        w->over = w->ai.done || w->over;
        if (o.idle) {
            CHECK(o.idle >= 2 && o.idle <= 9 && w->task.what.idles[o.idle - 2] > 0);
            w->idles++;
            w->body.idle = o.idle;
            w->idle_left = 2.0f;
        }
        w->idle_left -= STEP;
        if (w->idle_left <= 0.0f)
            w->body.idle = 0;
        w->evaded += pathwalk_evading(&w->ai.walk);
        w->body.yaw += o.turn;
        float s = sinf(w->body.yaw), c = cosf(w->body.yaw), length = hypotf(o.side, o.forward);
        float by = SPEED * STEP / (length > 1.0f ? length : 1.0f);
        w->body.effort = fminf(length, 1.0f);
        w->body.position.x += (o.side * c + o.forward * s) * by;
        w->body.position.y += (o.forward * c - o.side * s) * by;
        w->body.position.x = fminf(w->body.position.x, s_wall);
        w->west = fminf(w->west, w->body.position.x);
        w->east = fmaxf(w->east, w->body.position.x);
        w->off = fmaxf(w->off, fabsf(w->body.position.y));
    }
}

/* In a minute of steps this long, how often it's time to look round. */
static int reactions(float step)
{
    float left = ai_reaction_start(&s_dice);
    int count = 0;
    for (float t = 0.0f; t < 60.0f; t += step)
        count += ai_reactions(&left, step, &s_dice);
    return count;
}

/* One that swims or flies, put down off the height it lives at: it looks
 * for its way back up (or down), and gets there. */
static void test_height(float from)
{
    AiSequence w = { 0 };
    AiTask task = { .what = { .kind = AI_WANDER, .distance = 600 } };
    AiBody body = { .position = { 0.0f, 0.0f, 0.0f },
                    .half_x = 20.0f,
                    .half_y = 20.0f,
                    .height = 60.0f,
                    .walk_speed = SPEED,
                    .run_speed = SPEED,
                    .agent_height = 60.0f,
                    .agent_reach = 60.0f,
                    .by_z = true,
                    .only_swims = true };
    ai_sequence_init(&w, &task, 1, &s_dice);
    task.home = body.position;
    task.has_home = true;
    body.position.z = from;
    float limit = 5.0f * (float)M_PI * STEP, steepest = 0.0f; /* as fast as it turns */
    for (float t = 0.0f; t < 60.0f; t += STEP) {
        AiOrders o;
        ai_sequence_step(&w, &k_world, &body, false, STEP, &o);
        CHECK(fabsf(o.tilt) <= limit + 1e-4f);
        body.yaw += o.turn;
        body.pitch += o.tilt;
        body.effort = o.forward;
        float along = o.forward * SPEED * STEP * cosf(body.pitch);
        body.position.x += sinf(body.yaw) * along;
        body.position.y += cosf(body.yaw) * along;
        body.position.z -= o.forward * SPEED * STEP * sinf(body.pitch);
        steepest = from < 0.0f ? fminf(steepest, body.pitch) : fmaxf(steepest, body.pitch);
    }
    CHECK(fabsf(steepest) > 0.2f);         /* it looked the right way */
    CHECK(fabsf(body.position.z) < 64.0f); /* within what counts as there */
    CHECK(hypotf(body.position.x, body.position.y) < 700.0f);
}

int main(void)
{
    Walker w;
    printf("time to look round: as often, however long the steps\n");
    dice_seed(&s_dice, 9);
    const int often = reactions(1.0f / 60.0f);
    CHECK(often > 200 && often < 235); /* 0.25 s, and the frames it's noticed in */
    CHECK(abs(reactions(1.0f / 15.0f) - often) < 12 && abs(reactions(1.0f / 3.0f) - often) < 12);

    printf("a swimmer looks up and down for its way\n");
    make_world();
    test_height(-400.0f);
    test_height(400.0f);

    printf("it walks the points it can reach, and no farther than its distance\n");
    make_world();
    begin(&w, (AiPackage){ .distance = 850 }, 0.0f);
    live(&w, 300.0f);
    CHECK(w.idles == 0 && !w.over);
    CHECK(w.east > 700.0f && w.east < 900.0f); /* the third point, not the fourth */
    CHECK(w.west > -100.0f && w.off < 100.0f); /* nor the one on its own */

    printf("set up again, it uses the room it has\n");
    const int asked = s_asked;
    ai_sequence_init(&w.ai, &w.task, 1, &s_dice);
    live(&w, 10.0f);
    CHECK(asked > 0 && s_asked == asked);

    printf("one that wanders 0 stays, and plays its idles\n");
    begin(&w, (AiPackage){ .distance = 0, .idles = { 60, 0, 0, 30 } }, 0.0f);
    live(&w, 120.0f);
    CHECK(w.west == 0.0f && w.east == 0.0f && w.off == 0.0f);
    CHECK(w.idles > 20 && w.idles < 61); /* 2 seconds each */

    printf("one that may do either does both\n");
    begin(&w, (AiPackage){ .distance = 850, .idles = { 40 } }, 400.0f);
    live(&w, 300.0f);
    CHECK(w.idles > 5 && w.west < 100.0f && w.east > 700.0f);

    printf("one that greets the player on its way goes on after\n");
    begin(&w, (AiPackage){ .distance = 850, .idles = { 1 } }, 0.0f);
    for (int i = 0; i < 9000 && !(w.ai.wander.state == WANDER_WALK && w.body.position.x > 570.0f &&
                                  w.ai.wander.destination.x == 800.0f);
         i++)
        live(&w, STEP);
    AiWorld met = k_world;
    met.sees = in_sight;
    met.activate_distance = 100.0f; /* it's too far from all its places to stand here */
    met.player = w.body.position;
    met.greets_within = 180.0f;
    met.greets_for = 4.0f;
    met.greets_again = 512.0f;
    s_in = &met;
    w.east = 0.0f;
    w.ai.wander.idle_place = 1.45f; /* it's nearly time to look whether it stands well */
    live(&w, 3.0f);
    CHECK(w.ai.greeting.state == GREETING_NOW && w.east < 640.0f);
    live(&w, 6.0f);
    CHECK(w.ai.greeting.state == GREETING_DONE && w.east > 730.0f); /* there */
    s_in = &k_world;

    printf("its hours end, in the game's time, and it can begin again\n");
    begin(&w, (AiPackage){ .distance = 850, .hours = 1, .repeats = true }, 0.0f);
    live(&w, 110.0f);
    CHECK(!w.over);
    live(&w, 20.0f);
    CHECK(w.over);
    w.over = false;
    live(&w, 100.0f);
    CHECK(!w.over);

    printf("stopped by something, it steps aside, then goes elsewhere\n");
    begin(&w, (AiPackage){ .distance = 5000 }, 0.0f);
    s_wall = 500.0f;
    live(&w, 300.0f);
    CHECK(w.evaded > 10);
    CHECK(w.west < 100.0f && w.east > 450.0f);
    float before = w.body.position.x;
    s_wall = 1e9f;
    live(&w, 200.0f);
    CHECK(w.east > 1100.0f || before > 1100.0f); /* and to the end when it can */
    printf(s_failures ? "test_wander: %d checks failed\n" : "test_wander: ok\n", s_failures);
    return s_failures != 0;
}

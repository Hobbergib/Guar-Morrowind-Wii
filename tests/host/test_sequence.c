/* ai/sequence.c, ai/travel.c and ai/follow.c, on open ground without a path
 * grid: where travellers, followers and guides go, how far they keep, when
 * they run or wait, and when they're done. tools/airef walks thousands of
 * them beside OpenMW's own code; this says what they do. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ai/sequence.h"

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

#define STEP    (1.0f / 15.0f)
#define WALK    120.0f
#define RUN     300.0f
#define NOWHERE ((V3){ AI_NOWHERE, AI_NOWHERE, AI_NOWHERE })

/* The world: flat, whom they follow, a wall and a door across the way. */
static Dice s_dice;
static struct {
    V3 at;
    bool here;
    bool first;
    int followers;
    float widest;
} s_other;
static bool s_wall;  /* nobody sees past x = 500 */
static float s_door; /* a shut door across x here; 0: none */
static bool s_locked;
static bool s_turns;       /* the door that hit it still does */
static const char *s_cell; /* the interior; NULL: outside */

static bool blocked(void *ctx, V3 from, V3 to, AiRay ray)
{
    (void)ctx, (void)from, (void)to, (void)ray;
    return false;
}

static bool door(void *ctx, V3 at, float yaw, float distance)
{
    (void)ctx;
    return s_door != 0.0f && ai_faces_door(at, yaw, (V3){ s_door, at.y, 0.0f }, distance);
}

static void open_door(void *ctx, V3 at, float yaw, V3 next)
{
    if (door(ctx, at, yaw, 192.0f) && !s_locked && (at.x - s_door) * (next.x - s_door) < 0.0f)
        s_door = 0.0f;
}

static bool nowhere(void *ctx, V3 at)
{
    (void)ctx, (void)at;
    return false;
}

static bool occupied(void *ctx, V3 at, float radius)
{
    (void)ctx, (void)at, (void)radius;
    return false;
}

static bool turns(void *ctx, const void *cell, uint32_t index)
{
    (void)ctx, (void)cell;
    return s_turns && index == 7;
}

static bool find(void *ctx, AiTask *task, AiOther *other)
{
    (void)ctx;
    if (!s_other.here || strcmp(task->what.target, "player") != 0)
        return false;
    *other = (AiOther){ s_other.at, 64.0f, s_other.followers, s_other.widest, s_other.first, NULL };
    return true;
}

static bool sees(void *ctx, const AiOther *other)
{
    const AiBody *body = ctx;
    return !s_wall || (body->position.x < 500.0f) == (other->at.x < 500.0f);
}

static bool in_cell(void *ctx, const char *interior)
{
    (void)ctx;
    return s_cell && strcmp(s_cell, interior) == 0;
}

static bool in_square(void *ctx, float x, float y)
{
    (void)ctx;
    return !s_cell && x >= 0.0f && x < 8192.0f && y >= 0.0f && y < 8192.0f;
}

static uint16_t *room(void *ctx, int places)
{
    static uint16_t s_room[16];
    (void)ctx, (void)places;
    return s_room;
}

typedef struct Walker {
    AiSequence ai;
    AiTask tasks[4];
    AiBody body;
    AiWorld world;
    float seconds;    /* it has lived */
    float ran, stood; /* seconds of that */
    int ended;        /* packages */
    int idles;        /* idle3s asked for */
} Walker;

static void begin(Walker *w, const AiPackage *packages, int count, V3 at)
{
    *w = (Walker){ 0 };
    for (int i = 0; i < count; i++)
        w->tasks[i].what = packages[i];
    w->body = (AiBody){ .position = at,
                        .half_x = 20.0f,
                        .half_y = 20.0f,
                        .height = 60.0f,
                        .girth = 64.0f,
                        .walk_speed = WALK,
                        .run_speed = RUN,
                        .agent_height = 60.0f,
                        .agent_reach = 60.0f,
                        .opens_doors = true,
                        .idles = 0x3FC };
    w->world = (AiWorld){ .outside = !s_cell,
                          .dice = &s_dice,
                          .idle_chance = 0.75f,
                          .activate_distance = 192.0f,
                          .hours_a_second = 1.0f / 120.0f,
                          .blocked = blocked,
                          .door = door,
                          .edge = nowhere,
                          .occupied = occupied,
                          .wet = nowhere,
                          .open = open_door,
                          .turns = turns,
                          .find = find,
                          .sees = sees,
                          .in_cell = in_cell,
                          .in_square = in_square,
                          .room = room };
    ai_sequence_init(&w->ai, w->tasks, count, &s_dice);
}

/* As scene/actors.c does with its orders; other_speed: the one it follows
 * goes this fast east. */
static void live(Walker *w, float seconds, float other_speed)
{
    for (float t = 0.0f; t < seconds; t += STEP) {
        AiOrders o;
        w->world.ctx = &w->body;
        s_other.at.x += other_speed * STEP;
        const bool busy = w->ai.count > 0;
        ai_sequence_step(&w->ai, &w->world, &w->body, false, STEP, &o);
        w->ended += busy && w->ai.done;
        w->idles += o.idle == 3;
        w->seconds += STEP;
        w->body.runs = o.run;
        w->body.yaw += o.turn;
        const float length = hypotf(o.side, o.forward), s = sinf(w->body.yaw),
                    c = cosf(w->body.yaw);
        const float speed = o.run ? RUN : WALK, by = length > 1.0f ? 1.0f / length : 1.0f;
        w->body.effort = fminf(length, 1.0f);
        w->ran += o.run && length > 0.0f ? STEP : 0.0f;
        w->stood += length > 0.0f ? 0.0f : STEP;
        const float x = w->body.position.x + (o.side * c + o.forward * s) * by * speed * STEP;
        if (s_door != 0.0f && (x < s_door) != (w->body.position.x < s_door))
            continue; /* it bumps into the door */
        w->body.position.x = x;
        w->body.position.y += (o.forward * c - o.side * s) * by * speed * STEP;
    }
}

static float off(const Walker *w, V3 at)
{
    return hypotf(w->body.position.x - at.x, w->body.position.y - at.y);
}

static void reset(void)
{
    dice_seed(&s_dice, 3);
    s_other.at = (V3){ 300.0f, 0.0f, 0.0f };
    s_other.here = s_other.first = true;
    s_other.followers = 1;
    s_other.widest = 64.0f;
    s_wall = s_locked = false;
    s_door = 0.0f;
    s_cell = NULL;
}

static void test_travel(void)
{
    printf("travelling: there, then done\n");
    reset();
    Walker w;
    const V3 there = { 1000.0f, 500.0f, 0.0f };
    begin(&w, &(AiPackage){ .kind = AI_TRAVEL, .to = there }, 1, (V3){ 0 });
    live(&w, 5.0f, 0.0f);
    CHECK(w.ai.last == AI_TRAVEL && !w.ended, "after 5 s: %d, %d ended", w.ai.last, w.ended);
    live(&w, 10.0f, 0.0f);
    CHECK(off(&w, there) < 64.0f && w.ended == 1 && w.ran == 0.0f, "%f off, %d ended, ran %f s",
          off(&w, there), w.ended, w.ran);
    /* Nothing left to do: that's what's told, and that it's done. */
    CHECK(w.ai.count == 0 && w.ai.last == AI_NONE && w.ai.done, "%d left, last %d", w.ai.count,
          w.ai.last);

    printf("  too far to go it stays, and isn't done\n");
    begin(&w, &(AiPackage){ .kind = AI_TRAVEL, .to = { 7300.0f, 0.0f, 0.0f } }, 1, (V3){ 0 });
    live(&w, 10.0f, 0.0f);
    CHECK(w.body.position.x == 0.0f && !w.ended, "it went to %f, %d ended", w.body.position.x,
          w.ended);

    printf("  near enough for two seconds is there, when it can't get nearer\n");
    s_door = 960.0f;
    s_locked = true;
    begin(&w, &(AiPackage){ .kind = AI_TRAVEL, .to = { 1000.0f, 0.0f, 0.0f } }, 1, (V3){ 0 });
    live(&w, 8.5f, 0.0f);
    CHECK(!w.ended, "done already, at %f", w.body.position.x);
    live(&w, 3.0f, 0.0f);
    CHECK(w.ended == 1 && w.body.position.x < 960.0f, "%d ended, at %f", w.ended,
          w.body.position.x);

    printf("  a door in its way it opens, if it can\n");
    begin(&w, &(AiPackage){ .kind = AI_TRAVEL, .to = { 2000.0f, 0.0f, 0.0f } }, 1, (V3){ 0 });
    live(&w, 20.0f, 0.0f);
    CHECK(w.body.position.x < 960.0f && !w.ended, "through a locked door, to %f",
          w.body.position.x);
    s_locked = false;
    begin(&w, &(AiPackage){ .kind = AI_TRAVEL, .to = { 2000.0f, 0.0f, 0.0f } }, 1, (V3){ 0 });
    live(&w, 20.0f, 0.0f);
    CHECK(s_door == 0.0f && w.ended == 1, "the door's %s, it's at %f",
          s_door != 0.0f ? "shut" : "open", w.body.position.x);
}

static void test_follow(void)
{
    printf("following: it keeps its distance, and runs to catch up\n");
    reset();
    Walker w;
    const AiPackage follow = { .kind = AI_FOLLOW, .to = NOWHERE, .target = "player", .cell = "" };
    begin(&w, &follow, 1, (V3){ 0 });
    /* It keeps 64 (them) + 64 + 128 (itself, twice), give or take 30. */
    s_other.at.x = 280.0f;
    live(&w, 3.0f, 0.0f);
    CHECK(w.body.position.x == 0.0f, "280 off, it came to %f", w.body.position.x);
    /* Near them it goes slower, so it trails those who walk. */
    live(&w, 20.0f, 100.0f);
    CHECK(off(&w, s_other.at) > 286.0f && off(&w, s_other.at) < 420.0f && w.ran == 0.0f,
          "walking, %f off, ran %f s", off(&w, s_other.at), w.ran);
    live(&w, 10.0f, 0.0f);
    CHECK(fabsf(off(&w, s_other.at) - 256.0f) < 10.0f && w.stood > 5.0f && !w.ended,
          "stopped, %f off", off(&w, s_other.at));
    CHECK(fabsf(sinf(w.body.yaw) - 1.0f) < 0.01f, "it doesn't face them: %f", w.body.yaw);
    live(&w, 20.0f, 200.0f);
    CHECK(off(&w, s_other.at) < 520.0f && w.ran > 5.0f, "running, %f off, ran %f s",
          off(&w, s_other.at), w.ran);

    printf("  not until it's near and sees them, and only while they're here\n");
    reset();
    s_other.at.x = 700.0f; /* 256 and 384 is as far as it looks */
    begin(&w, &follow, 1, (V3){ 0 });
    live(&w, 5.0f, 0.0f);
    CHECK(w.body.position.x == 0.0f && !w.tasks[0].spotted, "it came from too far");
    s_other.at.x = 600.0f;
    s_wall = true;
    live(&w, 5.0f, 0.0f);
    CHECK(w.body.position.x == 0.0f, "it saw them through a wall");
    s_wall = false;
    live(&w, 5.0f, 0.0f);
    CHECK(w.tasks[0].spotted && off(&w, s_other.at) < 300.0f, "%f off", off(&w, s_other.at));
    s_other.here = false;
    s_other.at.x = 3000.0f;
    float was = w.body.position.x;
    live(&w, 5.0f, 0.0f);
    CHECK(w.body.position.x == was && !w.ended, "nobody's here and it went to %f",
          w.body.position.x);
    s_other.here = true;
    live(&w, 5.0f, 0.0f);
    CHECK(w.body.position.x > was + 500.0f, "they're back, it's at %f", w.body.position.x);

    printf("  one who began after others keeps farther off\n");
    reset();
    s_other.at.x = 600.0f;
    s_other.followers = 2;
    s_other.first = false;
    s_other.widest = 70.0f;
    begin(&w, &follow, 1, (V3){ 0 });
    live(&w, 10.0f, 0.0f);
    /* 70 + 128 more. */
    CHECK(fabsf(off(&w, s_other.at) - 454.0f) < 40.0f, "the second is %f off", off(&w, s_other.at));

    printf("  for so many hours, or to a place\n");
    reset();
    AiPackage some = follow;
    some.hours = 0.1f; /* 12 seconds */
    begin(&w, &some, 1, (V3){ 0 });
    live(&w, 11.0f, 0.0f);
    CHECK(!w.ended, "already over");
    live(&w, 2.0f, 0.0f);
    CHECK(w.ended == 1 && w.ai.count == 0, "%d ended, %d left", w.ended, w.ai.count);
    some = follow;
    some.to = (V3){ 1500.0f, 0.0f, 0.0f };
    begin(&w, &some, 1, (V3){ 0 });
    live(&w, 30.0f, 100.0f);
    CHECK(w.ended == 1 && fabsf(w.body.position.x - 1244.0f) < 40.0f, "%d ended, at %f", w.ended,
          w.body.position.x);
    /* A place in an interior only counts there. */
    reset();
    some.cell = "Arrille's Tradehouse";
    begin(&w, &some, 1, (V3){ 0 });
    live(&w, 30.0f, 100.0f);
    CHECK(!w.ended, "it ended outside");
    reset();
    s_cell = "Arrille's Tradehouse";
    begin(&w, &some, 1, (V3){ 0 });
    live(&w, 30.0f, 100.0f);
    CHECK(w.ended == 1, "it didn't end inside");
}

static void test_escort(void)
{
    printf("leading: it waits for who falls behind\n");
    reset();
    Walker w;
    AiPackage lead = {
        .kind = AI_ESCORT, .to = { 2000.0f, 0.0f, 0.0f }, .target = "player", .cell = ""
    };
    begin(&w, &lead, 1, (V3){ 0 });
    s_other.at.x = -200.0f;
    live(&w, 10.0f, 0.0f);
    /* It lets them be 450 behind at first, then its size (60) and 450. */
    CHECK(fabsf(w.body.position.x - 310.0f) < 15.0f && w.idles > 20,
          "it waits at %f, idle3 %d times", w.body.position.x, w.idles);
    /* And goes on once they're within 250 and its size. */
    s_other.at.x = -20.0f;
    live(&w, 2.0f, 0.0f);
    CHECK(w.body.position.x < 325.0f, "they're 330 behind, it went on to %f", w.body.position.x);
    s_other.at.x = 20.0f;
    live(&w, 30.0f, 110.0f);
    CHECK(w.ended == 1 && off(&w, lead.to) < 70.0f && w.ran == 0.0f, "%d ended, %f off", w.ended,
          off(&w, lead.to));

    printf("  only in the interior it's told, for so many hours, or nowhere\n");
    reset();
    s_cell = "Balmora, Guild of Mages";
    lead.cell = "Balmora, Guild of Fighters";
    begin(&w, &lead, 1, (V3){ 0 });
    live(&w, 10.0f, 0.0f);
    CHECK(w.body.position.x == 0.0f && !w.ended && !w.idles, "it leads the way in another cell");
    s_cell = lead.cell;
    live(&w, 3.0f, 0.0f);
    CHECK(w.body.position.x > 200.0f, "it doesn't in the right one");
    reset();
    lead = (AiPackage){ .kind = AI_ESCORT, .to = NOWHERE, .target = "player", .cell = "" };
    begin(&w, &lead, 1, (V3){ 0 });
    live(&w, STEP, 0.0f);
    CHECK(w.ended == 1, "nowhere to go, and it goes on");
    lead.to = (V3){ 100.0f, 100.0f, AI_NOWHERE }; /* a spot in this cell, no height */
    begin(&w, &lead, 1, (V3){ 0 });
    live(&w, 1.0f, 0.0f);
    CHECK(!w.ended, "it's over in the cell it's to end in");
    lead.to.x = 9000.0f;
    begin(&w, &lead, 1, (V3){ 0 });
    live(&w, STEP, 0.0f);
    CHECK(w.ended == 1, "it goes on in another");
    lead = (AiPackage){ .kind = AI_ESCORT,
                        .hours = 0.05f,
                        .to = { 5000.0f, 0.0f, 0.0f },
                        .target = "nobody",
                        .cell = "" };
    begin(&w, &lead, 1, (V3){ 0 });
    live(&w, 5.0f, 0.0f);
    CHECK(w.body.position.x == 0.0f && !w.ended, "it leads nobody to %f", w.body.position.x);
    live(&w, 2.0f, 0.0f);
    CHECK(w.ended == 1, "its hours aren't over");
}

static void test_sequence(void)
{
    printf("one after another: who repeats goes to the back\n");
    reset();
    Walker w;
    const V3 a = { 400.0f, 0.0f, 0.0f }, b = { 0.0f, 400.0f, 0.0f };
    const AiPackage round[] = {
        { .kind = AI_TRAVEL, .repeats = true, .to = a },
        { .kind = AI_WANDER, .hours = 0.05f }, /* once: it stands for 6 seconds */
        { .kind = AI_TRAVEL, .repeats = true, .to = b },
    };
    begin(&w, round, 3, (V3){ 0 });
    live(&w, 5.0f, 0.0f);
    CHECK(w.ended == 1 && off(&w, a) < 64.0f && w.ai.last == AI_WANDER,
          "%d ended, %f off, doing %d", w.ended, off(&w, a), w.ai.last);
    live(&w, 14.0f, 0.0f);
    CHECK(w.ended == 3 && w.ai.count == 2 && w.ai.last == AI_TRAVEL, "%d ended, %d left, doing %d",
          w.ended, w.ai.count, w.ai.last);
    live(&w, 6.0f, 0.0f);
    CHECK(w.ended == 4 && w.tasks[0].what.to.y == b.y, "%d ended, going to %f %f", w.ended,
          w.tasks[0].what.to.x, w.tasks[0].what.to.y);

    printf("  what a script gives takes the place of them all\n");
    const AiPackage follow = { .kind = AI_FOLLOW, .to = NOWHERE, .target = "player", .cell = "" };
    ai_sequence_give(&w.ai, &follow, &s_dice);
    CHECK(w.ai.count == 1 && ai_sequence_now(&w.ai)->what.kind == AI_FOLLOW, "%d to do",
          w.ai.count);
    live(&w, 1.0f, 0.0f);
    CHECK(w.ai.last == AI_FOLLOW && !w.ai.done, "it does %d", w.ai.last);
    const uint32_t number = w.tasks[0].number;
    ai_sequence_give(&w.ai, &follow, &s_dice);
    CHECK(w.tasks[0].number > number, "told again it's no later than before");

    printf("  who follows: at once, or after wandering, not after a journey\n");
    const AiPackage later[] = { { .kind = AI_WANDER, .hours = 1.0f }, follow };
    begin(&w, later, 2, (V3){ 0 });
    CHECK(ai_sequence_follows(&w.ai) == &w.tasks[1], "after wandering it doesn't count");
    const AiPackage after[] = { { .kind = AI_TRAVEL, .to = a }, follow };
    begin(&w, after, 2, (V3){ 0 });
    CHECK(!ai_sequence_follows(&w.ai), "on its way it counts");

    printf("  out of the AI's range only a traveller goes on\n");
    AiOrders o;
    w.world.ctx = &w.body;
    live(&w, 0.5f, 0.0f);
    ai_sequence_step(&w.ai, &w.world, &w.body, true, STEP, &o);
    CHECK(o.forward > 0.0f, "a traveller stands");
    begin(&w, &follow, 1, (V3){ 0 });
    s_other.at.x = 600.0f;
    live(&w, 1.0f, 0.0f);
    ai_sequence_step(&w.ai, &w.world, &w.body, true, STEP, &o);
    CHECK(o.forward == 0.0f && !w.ai.done, "a follower goes on");
}

static void test_door(void)
{
    printf("a door swings into it: it runs from it, then goes on\n");
    reset();
    Walker w;
    const AiPackage go = { .kind = AI_TRAVEL, .to = { 1000.0f, 0.0f, 0.0f } };
    begin(&w, &go, 1, (V3){ 0 });
    live(&w, 2.0f, 0.0f);
    const float was = w.body.position.x;
    s_turns = true;
    ai_sequence_avoid(&w.ai, (V3){ was + 50.0f, 0.0f, 0.0f }, NULL, 7);
    live(&w, 0.9f, 0.0f);
    CHECK(w.body.position.x < was - 100.0f && w.ran > 0.4f, "from %f to %f, ran %f s", was,
          w.body.position.x, w.ran);
    CHECK(w.ai.avoid.on && w.ai.last == AI_TRAVEL && !w.ai.done, "it stopped too soon");
    live(&w, 1.0f, 0.0f);
    CHECK(!w.ai.avoid.on, "a second later it still runs");
    live(&w, 12.0f, 0.0f);
    CHECK(w.ended == 1 && off(&w, go.to) < 64.0f, "then it's %f off", off(&w, go.to));

    printf("  not once the door's still; another way if that one gets it nowhere\n");
    begin(&w, &go, 1, (V3){ 0 });
    ai_sequence_avoid(&w.ai, (V3){ 50.0f, 0.0f, 0.0f }, NULL, 7);
    s_turns = false;
    live(&w, STEP, 0.0f);
    CHECK(!w.ai.avoid.on, "it runs from a door that's still");
    s_turns = true;
    begin(&w, &go, 1, (V3){ 0 });
    ai_sequence_avoid(&w.ai, (V3){ 50.0f, 0.0f, 0.0f }, NULL, 7);
    int ways = 0;
    for (int i = 0; i < 20 * 15; i++) { /* held where it is */
        live(&w, STEP * 0.5f, 0.0f);
        w.body.position = (V3){ 0 };
        ways |= 1 << w.ai.avoid.way;
    }
    CHECK(w.ai.avoid.on && ways == 15, "ways tried: %x", ways);
}

/* Told to go east (or nothing), with the player standing north of the way. */
static void meet(Walker *w, const AiPackage *package, float within)
{
    reset();
    begin(w, package, package ? 1 : 0, (V3){ 0 });
    w->world.player = (V3){ 300.0f, 100.0f, 0.0f };
    w->world.greets_within = within;
    w->world.greets_for = 4.0f;
    w->world.greets_again = 512.0f;
}

/* How long someone with nothing to do greets the player, with steps this
 * long; 0: for more than two minutes. */
static float greets_for(float seconds, float step)
{
    Walker w;
    meet(&w, NULL, 1000.0f);
    w.world.ctx = &w.body;
    w.world.greets_for = seconds;
    float began = 0.0f;
    for (float t = 0.0f; t < 120.0f; t += step) {
        AiOrders o;
        ai_sequence_step(&w.ai, &w.world, &w.body, false, step, &o);
        if (w.ai.greeting.state == GREETING_NONE)
            began = t + step;
        else if (w.ai.greeting.state == GREETING_DONE)
            return t - began;
    }
    return 0.0f;
}

static void test_greeting(void)
{
    printf("a greeting takes as long, however long the steps\n");
    const float steps[] = { 1.0f / 60.0f, STEP, 0.1f, 0.2f, 0.24f, 0.4f };
    for (size_t i = 0; i < sizeof steps / sizeof steps[0]; i++)
        CHECK(fabsf(greets_for(4.0f, steps[i]) - 4.0f) < 0.25f, "%f s with steps of %f",
              greets_for(4.0f, steps[i]), steps[i]);
    CHECK(fabsf(greets_for(100.0f, STEP) - 100.0f) < 0.5f, "%f s of 100", greets_for(100.0f, STEP));

    printf("the player's near its way: it stops, turns to them, then goes on\n");
    Walker w;
    const AiPackage go = { .kind = AI_TRAVEL, .to = { 2000.0f, 0.0f, 0.0f } };
    meet(&w, &go, 180.0f);
    live(&w, 1.0f, 0.0f);
    CHECK(w.ai.greeting.state == GREETING_NONE && w.body.position.x > 100.0f, "from %f off",
          off(&w, w.world.player));
    live(&w, 2.0f, 0.0f);
    const float at = w.body.position.x;
    const V3 to = w.world.player;
    CHECK(w.ai.greeting.state == GREETING_NOW && at > 150.0f && at < 260.0f, "it's at %f", at);
    CHECK(fabsf(w.body.yaw - atan2f(to.x - at, to.y)) < 0.1f, "it looks %f", w.body.yaw);
    live(&w, 2.0f, 0.0f);
    CHECK(w.body.position.x == at, "it went on to %f", w.body.position.x);
    live(&w, 2.0f, 0.0f);
    CHECK(w.ai.greeting.state == GREETING_DONE && w.body.position.x > at + 50.0f, "it's at %f",
          w.body.position.x);

    printf("  again only once they've been far enough off\n");
    w.world.player = w.body.position;
    live(&w, 1.0f, 0.0f);
    CHECK(w.ai.greeting.state == GREETING_DONE, "at once");
    w.world.player.y = 600.0f;
    live(&w, 0.5f, 0.0f);
    CHECK(w.ai.greeting.state == GREETING_NONE, "600 is too near");
    w.world.player = w.body.position;
    live(&w, 1.0f, 0.0f);
    CHECK(w.ai.greeting.state == GREETING_NOW, "it doesn't greet them again");

    printf("  not if it can't, or doesn't see them, or is in the water, or follows someone\n");
    meet(&w, &go, 0.0f);
    live(&w, 4.0f, 0.0f);
    CHECK(w.body.position.x > 400.0f, "it has no Hello setting, but stopped");
    meet(&w, &go, 180.0f);
    s_wall = true;
    w.world.player.x = 600.0f; /* nobody sees past 500 */
    live(&w, 4.0f, 0.0f);
    CHECK(w.ai.greeting.state == GREETING_NONE && w.body.position.x > 400.0f, "through a wall");
    meet(&w, &go, 180.0f);
    w.body.swims = true;
    live(&w, 3.0f, 0.0f);
    CHECK(w.ai.greeting.state == GREETING_NONE, "swimming");
    const AiPackage follow = { .kind = AI_FOLLOW, .to = NOWHERE, .target = "player", .cell = "" };
    meet(&w, &follow, 1000.0f);
    live(&w, 3.0f, 0.0f);
    CHECK(w.ai.greeting.state == GREETING_NONE, "following");

    printf("  a wanderer stands till its idle2 is over, one with nothing to do greets too\n");
    const AiPackage stay = { .kind = AI_WANDER, .idles = { 0, 100 } }; /* idle3 */
    meet(&w, &stay, 1000.0f);
    AiOrders o;
    w.world.ctx = &w.body;
    int asked = 0;
    for (float t = 0.0f; t < 3.0f; t += STEP) {
        ai_sequence_step(&w.ai, &w.world, &w.body, false, STEP, &o);
        asked += o.idle == 2;
    }
    CHECK(asked > 20 && w.ai.wander.greeting, "asked for idle2 %d times", asked);
    w.body.idle = 2;
    for (float t = 0.0f; t < 3.0f; t += STEP)
        ai_sequence_step(&w.ai, &w.world, &w.body, false, STEP, &o);
    CHECK(w.ai.greeting.state == GREETING_DONE && w.ai.wander.greeting, "it didn't wait");
    w.body.idle = 0;
    ai_sequence_step(&w.ai, &w.world, &w.body, false, STEP, &o);
    CHECK(!w.ai.wander.greeting, "it still waits");
    begin(&w, NULL, 0, (V3){ 0 });
    w.world.player = (V3){ 100.0f, 0.0f, 0.0f };
    w.world.greets_within = 180.0f;
    w.world.greets_for = 4.0f;
    w.world.greets_again = 512.0f;
    live(&w, 1.0f, 0.0f);
    CHECK(w.ai.greeting.state == GREETING_NOW, "with nothing to do");
}

int main(void)
{
    test_greeting();
    test_door();
    test_travel();
    test_follow();
    test_escort();
    test_sequence();
    printf(s_failures ? "test_sequence: %d checks failed\n" : "test_sequence: ok\n", s_failures);
    return s_failures != 0;
}

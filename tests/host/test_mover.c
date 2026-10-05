/* Host tests for physics/sweep.c and physics/mover.c: falling onto a floor,
 * walls, sliding, stairs up and down, slopes, ledges. */
#include <math.h>
#include <stdio.h>

#include "physics/mover.h"

static int s_failures;

#define CHECK(cond)                                                                  \
    do {                                                                             \
        if (!(cond)) {                                                               \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            s_failures++;                                                            \
        }                                                                            \
    } while (0)

#define MAX_TRIS 2048
static PhysTri s_tris[MAX_TRIS];
static int s_count;

static V3 p(float x, float y, float z)
{
    V3 v = { x, y, z };
    return v;
}

/* A player-sized box (OpenMW's base_anim.nif box is about this). */
static const V3 k_half = { 29.0f, 29.0f, 66.5f };

/* A quad a b c d (in order round its edge) as two triangles. */
static void quad(V3 a, V3 b, V3 c, V3 d)
{
    if (s_count + 2 > MAX_TRIS)
        return;
    s_tris[s_count++] = (PhysTri){ { a, b, c } };
    s_tris[s_count++] = (PhysTri){ { a, c, d } };
}

/* A level floor at height z over x0..x1, y -1000..1000. */
static void floor_at(float z, float x0, float x1)
{
    quad(p(x0, -1000, z), p(x1, -1000, z), p(x1, 1000, z), p(x0, 1000, z));
}

/* A wall across x = x0, from z0 to z1. */
static void wall_x(float x0, float z0, float z1)
{
    quad(p(x0, -1000, z0), p(x0, 1000, z0), p(x0, 1000, z1), p(x0, -1000, z1));
}

static void run(Mover *m, float vx, float vy, float seconds)
{
    for (float t = 0.0f; t < seconds; t += 1.0f / 60.0f)
        mover_step(m, vx, vy, 1.0f / 60.0f, s_tris, s_count);
}

static void test_falls_onto_a_floor(void)
{
    s_count = 0;
    floor_at(0, -1000, 1000);
    Mover m;
    mover_init(&m, p(0, 0, 300), k_half);
    run(&m, 0, 0, 2.0f);
    CHECK(m.on_ground);
    CHECK(fabsf(m.feet.z - 1.0f) < 0.5f); /* OpenMW's ground offset */
    /* It stays there. */
    run(&m, 0, 0, 1.0f);
    CHECK(m.on_ground && fabsf(m.feet.z - 1.0f) < 0.5f);
}

static void test_wall_stops_and_slides(void)
{
    s_count = 0;
    floor_at(0, -1000, 1000);
    wall_x(200, -10, 300);
    Mover m;
    mover_init(&m, p(0, 0, 1), k_half);
    run(&m, 0, 0, 0.5f);
    run(&m, 300, 0, 2.0f);
    CHECK(m.feet.x < 200.0f - 28.0f && m.feet.x > 200.0f - 31.0f); /* its radius away */
    CHECK(m.on_ground);
    /* At an angle: stopped across, sliding along. */
    float y0 = m.feet.y;
    run(&m, 300, 300, 1.0f);
    CHECK(m.feet.x < 200.0f - 28.0f);
    CHECK(m.feet.y > y0 + 250.0f);
}

/* Steps of rise high, 40 deep, starting at x = 100. */
static void stairs(float rise, int steps)
{
    s_count = 0;
    floor_at(0, -1000, 100);
    for (int i = 0; i < steps; i++) {
        float x = 100.0f + 40.0f * (float)i, z = rise * (float)(i + 1);
        wall_x(x, z - rise, z);
        quad(p(x, -1000, z), p(x + 40, -1000, z), p(x + 40, 1000, z), p(x, 1000, z));
    }
    float top = rise * (float)steps, end = 100.0f + 40.0f * (float)steps;
    floor_at(top, end, 2000);
}

static void test_climbs_stairs(void)
{
    stairs(20.0f, 8);
    Mover m;
    mover_init(&m, p(0, 0, 1), k_half);
    run(&m, 0, 0, 0.5f);
    run(&m, 200, 0, 4.0f);
    CHECK(m.feet.x > 600.0f);
    CHECK(fabsf(m.feet.z - 160.0f) < 2.0f);
    CHECK(m.on_ground);
}

static void test_too_high_to_step(void)
{
    stairs(50.0f, 1); /* one 50-unit block: over OpenMW's 34 */
    Mover m;
    mover_init(&m, p(0, 0, 1), k_half);
    run(&m, 0, 0, 0.5f);
    run(&m, 200, 0, 2.0f);
    CHECK(m.feet.x < 100.0f - 28.0f); /* the box, its half width from the block */
    CHECK(m.feet.z < 2.0f);
}

static void test_walks_down_stairs_on_the_ground(void)
{
    stairs(20.0f, 8);
    Mover m;
    mover_init(&m, p(800, 0, 161), k_half);
    run(&m, 0, 0, 0.5f);
    CHECK(m.on_ground && fabsf(m.feet.z - 161.0f) < 0.5f);
    int airborne = 0;
    for (int i = 0; i < 240; i++) {
        mover_step(&m, -200, 0, 1.0f / 60.0f, s_tris, s_count);
        airborne += !m.on_ground;
    }
    CHECK(m.feet.x < 50.0f);
    CHECK(fabsf(m.feet.z - 1.0f) < 0.5f); /* OpenMW's ground offset */
    CHECK(airborne == 0);                 /* kept to the steps, not falling down them */
}

/* A ramp rising at angle degrees from x = 0 for x1 units across. */
static void ramp(float degrees, float x1)
{
    s_count = 0;
    float h = tanf(degrees * 3.14159265f / 180.0f) * x1;
    floor_at(0, -1000, 0);
    quad(p(0, -1000, 0), p(x1, -1000, h), p(x1, 1000, h), p(0, 1000, 0));
    floor_at(h, x1, 2000);
}

static void test_slopes(void)
{
    ramp(30.0f, 300.0f);
    Mover m;
    mover_init(&m, p(-100, 0, 1), k_half);
    run(&m, 0, 0, 0.5f);
    run(&m, 200, 0, 3.0f);
    CHECK(m.feet.x > 300.0f); /* up a 30-degree ramp */
    CHECK(fabsf(m.feet.z - tanf(30.0f * 3.14159265f / 180.0f) * 300.0f) < 2.0f);

    ramp(60.0f, 300.0f);
    mover_init(&m, p(-100, 0, 1), k_half);
    run(&m, 0, 0, 0.5f);
    run(&m, 200, 0, 3.0f);
    CHECK(m.feet.x < 60.0f); /* not up a 60-degree one */
    CHECK(m.feet.z < 80.0f);

    /* Dropped onto the steep one, it slides off it. */
    mover_init(&m, p(150, 0, 400), k_half);
    run(&m, 0, 0, 4.0f);
    CHECK(m.feet.x < 20.0f);
    CHECK(m.on_ground);
}

static void test_walks_off_a_ledge(void)
{
    s_count = 0;
    floor_at(200, -1000, 300); /* a platform 200 up, ending at x = 300 */
    wall_x(300, 0, 200);
    floor_at(0, 300, 2000);
    Mover m;
    mover_init(&m, p(0, 0, 201), k_half);
    run(&m, 0, 0, 0.5f);
    CHECK(m.on_ground && fabsf(m.feet.z - 201.0f) < 0.5f);
    bool fell = false;
    for (int i = 0; i < 180; i++) {
        mover_step(&m, 200, 0, 1.0f / 60.0f, s_tris, s_count);
        fell |= !m.on_ground;
    }
    CHECK(fell);
    CHECK(m.on_ground && fabsf(m.feet.z - 1.0f) < 0.5f);
    CHECK(m.feet.x > 400.0f);
}

static void test_box_trace(void)
{
    s_count = 0;
    floor_at(0, -1000, 1000);
    Trace t;
    sweep_box(k_half, p(0, 0, 166.5f), p(0, 0, -33.5f), s_tris, s_count, &t);
    CHECK(t.hit);
    CHECK(fabsf(t.fraction - 0.5f) < 0.001f); /* 100 down to touch, of 200 */
    CHECK(fabsf(t.end.z - 66.5f) < 0.01f);
    CHECK(t.normal.z > 0.99f);
    sweep_box(k_half, p(0, 0, 166.5f), p(0, 0, 216.5f), s_tris, s_count, &t);
    CHECK(!t.hit && t.fraction == 1.0f); /* moving away */
    /* Sideways along the floor, just touching it: nothing stops it. */
    sweep_box(k_half, p(0, 0, 66.5f), p(100, 0, 66.5f), s_tris, s_count, &t);
    CHECK(!t.hit);
    /* A wall: the box's side touches it, a half width away. */
    wall_x(200, -10, 300);
    sweep_box(k_half, p(0, 0, 100), p(400, 0, 100), s_tris, s_count, &t);
    CHECK(t.hit && fabsf(t.end.x - (200.0f - 29.0f)) < 0.01f && t.normal.x < -0.99f);
}

static void test_placed_under_a_floor_lands_on_it(void)
{
    s_count = 0;
    floor_at(0, -1000, 1000);
    Mover m;
    mover_init(&m, p(0, 0, -20), k_half); /* a door's marker a little under the floor */
    run(&m, 0, 0, 1.0f);
    CHECK(m.on_ground);
    CHECK(fabsf(m.feet.z - 1.0f) < 0.5f);
}

/* Steep, bumpy land (slopes up to about 65 degrees), split as the Wii
 * splits it: 16 x 16 quads of 128 units round the origin. */
static float hill(float x, float y)
{
    return 160.0f * sinf(x / 150.0f) * cosf(y / 190.0f) + 60.0f * sinf((x + y) / 90.0f);
}

static void hills(void)
{
    s_count = 0;
    for (int qy = -8; qy < 8; qy++)
        for (int qx = -8; qx < 8; qx++) {
            float x0 = qx * 128.0f, y0 = qy * 128.0f, x1 = x0 + 128.0f, y1 = y0 + 128.0f;
            V3 a = p(x0, y0, hill(x0, y0)), b = p(x1, y0, hill(x1, y0));
            V3 c = p(x0, y1, hill(x0, y1)), d = p(x1, y1, hill(x1, y1));
            s_tris[s_count++] = (PhysTri){ { a, d, c } };
            s_tris[s_count++] = (PhysTri){ { a, b, d } };
        }
}

/* The land's height under (x, y), on its triangles. */
static float land(float x, float y)
{
    float fx = x / 128.0f, fy = y / 128.0f;
    float qx = floorf(fx), qy = floorf(fy), u = fx - qx, v = fy - qy;
    float x0 = qx * 128.0f, y0 = qy * 128.0f;
    float h00 = hill(x0, y0), h10 = hill(x0 + 128, y0), h01 = hill(x0, y0 + 128);
    float h11 = hill(x0 + 128, y0 + 128);
    return v > u ? h00 + (h11 - h01) * u + (h01 - h00) * v
                 : h00 + (h10 - h00) * u + (h11 - h10) * v;
}

static void test_never_under_the_land(void)
{
    hills();
    Mover m;
    mover_init(&m, p(0, 0, land(0, 0) + 1), k_half);
    unsigned seed = 7;
    float lowest = 1e9f;
    for (int i = 0; i < 60 * 60; i++) {
        if (i % 40 == 0)
            seed = seed * 1103515245u + 12345u;
        float angle = (float)(seed >> 16) / 65536.0f * 6.2831853f;
        float vx = sinf(angle) * 252.0f, vy = cosf(angle) * 252.0f;
        if (fabsf(m.feet.x) > 700.0f)
            vx = -copysignf(252.0f, m.feet.x); /* turn back before the edge */
        if (fabsf(m.feet.y) > 700.0f)
            vy = -copysignf(252.0f, m.feet.y);
        mover_step(&m, vx, vy, 1.0f / 60.0f, s_tris, s_count);
        float below = m.feet.z - land(m.feet.x, m.feet.y);
        if (below < lowest)
            lowest = below;
    }
    printf("  hills: lowest the feet got, against the land: %.2f\n", lowest);
    CHECK(lowest > -2.0f);
}

int main(void)
{
    test_box_trace();
    test_falls_onto_a_floor();
    test_wall_stops_and_slides();
    test_climbs_stairs();
    test_too_high_to_step();
    test_walks_down_stairs_on_the_ground();
    test_slopes();
    test_walks_off_a_ledge();
    test_placed_under_a_floor_lands_on_it();
    test_never_under_the_land();
    if (s_failures) {
        fprintf(stderr, "mover: %d checks failed\n", s_failures);
        return 1;
    }
    printf("mover: all tests passed\n");
    return 0;
}

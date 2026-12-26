/* Host tests for physics/sweep.c, actorsweep.c, ray.c and mover.c:
 * falling onto a floor, walls, sliding, stairs up and down, slopes, ledges,
 * other actors' boxes. */
#include <math.h>
#include <stddef.h>
#include <stdio.h>

#include "physics/bulletcast.h"
#include "physics/mover.h"
#include "physics/ray.h"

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

static V3 normalized_p(float x, float y, float z)
{
    float l = sqrtf(x * x + y * y + z * z);
    return p(x / l, y / l, z / l);
}

/* A player-sized box (OpenMW's base_anim.nif box is about this). */
static const V3 k_half = { 29.0f, 29.0f, 66.5f };

static const V3 k_middle = { 0, 0, 0 }; /* where the triangles are measured from */

/* The triangles, and no actors. */
static const PhysWorld *around(void)
{
    static PhysWorld world;
    world = (PhysWorld){ { s_tris, s_count, k_middle, NULL, 0 }, NULL, 0 };
    return &world;
}

static void move(Mover *m, V3 movement)
{
    mover_move(m, movement, movement, 1.0f / 60.0f, around());
}

static void walk(Mover *m, float vx, float vy)
{
    move(m, p(vx, vy, 0));
}

static void unstuck(Mover *m, V3 movement)
{
    mover_unstuck(m, movement, around());
}

static bool down(Mover *m, float max_height, const PhysTri *line, int count)
{
    return mover_trace_down(m, max_height, around(), line, count);
}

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
        walk(m, vx, vy);
}

static void test_ray(void)
{
    PhysTri t = { { p(-10, 50, -10), p(10, 50, -10), p(0, 50, 10) } };
    float d;
    CHECK(ray_hits_triangle(p(0, 1, 0), &t, &d) && fabsf(d - 50.0f) < 1e-4f);
    CHECK(!ray_hits_triangle(p(0, -1, 0), &t, &d));           /* behind */
    CHECK(!ray_hits_triangle(p(1, 0, 0), &t, &d));            /* along */
    CHECK(!ray_hits_triangle(normalized_p(1, 1, 0), &t, &d)); /* beside */
    PhysTri back = { { p(-10, 50, -10), p(0, 50, 10), p(10, 50, -10) } };
    CHECK(ray_hits_triangle(p(0, 1, 0), &back, &d)); /* from the other side too */

    /* A box 10 each way against a wall 12 away, then 8 away. */
    PhysTri wall = { { p(12, -50, -50), p(12, 50, -50), p(12, 0, 50) } };
    CHECK(box_triangle_depth(p(10, 10, 10), &wall) == 0.0f);
    PhysTri near_wall = { { p(8, -50, -50), p(8, 50, -50), p(8, 0, 50) } };
    CHECK(box_triangle_depth(p(10, 10, 10), &near_wall) > 0.0f);
    /* Diagonal, missing the box's corner: apart along the normal only. */
    PhysTri slant = { { p(30, 0, -50), p(0, 30, -50), p(15, 15, 50) } };
    CHECK(box_triangle_depth(p(10, 10, 10), &slant) == 0.0f);

    /* Depth: the wall 8 away is 2 deep (10 - 8); 6 away, 4. */
    CHECK(fabsf(box_triangle_depth(p(10, 10, 10), &near_wall) - 2.0f) < 1e-4f);
    PhysTri deeper = { { p(6, -50, -50), p(6, 50, -50), p(6, 0, 50) } };
    CHECK(fabsf(box_triangle_depth(p(10, 10, 10), &deeper) - 4.0f) < 1e-4f);

    /* Spheres: ahead, from outside; behind; beside; from inside. */
    CHECK(ray_hits_sphere(p(0, 1, 0), p(0, 100, 0), 20, &d) && fabsf(d - 80.0f) < 1e-3f);
    CHECK(!ray_hits_sphere(p(0, -1, 0), p(0, 100, 0), 20, &d));
    CHECK(!ray_hits_sphere(p(1, 0, 0), p(0, 100, 0), 20, &d));
    CHECK(ray_hits_sphere(p(0, 1, 0), p(0, 30, 0), 50, &d) && d == 0.0f); /* inside, at it */
    CHECK(!ray_hits_sphere(p(0, -1, 0), p(0, 30, 0), 50, &d));            /* inside, looking away */
    CHECK(!ray_hits_sphere(p(1, 0, 0), p(0, 30, 0), 50, &d)); /* inside, looking aside */

    /* Boxes: ahead, behind, beside, aslant through a corner, along a side and
     * just outside it; from inside. */
    const V3 half = p(20, 10, 60);
    CHECK(ray_hits_box(p(0, 1, 0), p(5, 100, 0), half, &d) && fabsf(d - 90.0f) < 1e-3f);
    CHECK(!ray_hits_box(p(0, -1, 0), p(5, 100, 0), half, &d));
    CHECK(!ray_hits_box(p(0, 1, 0), p(21, 100, 0), half, &d));
    CHECK(ray_hits_box(p(0, 1, 0), p(20, 100, 0), half, &d));
    CHECK(ray_hits_box(p(0.6f, 0.8f, 0), p(60, 80, 0), half, &d) && fabsf(d - 87.5f) < 1e-3f);
    CHECK(!ray_hits_box(p(0.6f, 0.8f, 0), p(20, 80, 0), half, &d));
    CHECK(ray_hits_box(p(0, 1, 0), p(0, 5, 0), half, &d) && d == 0.0f);
}

static void test_traced_down(void)
{
    s_count = 0;
    floor_at(0, -1000, 1000);
    floor_at(300, -1000, 1000); /* a floor above: the trace starts under it */
    Mover m;
    mover_init(&m, p(0, 0, 120), k_half);
    CHECK(down(&m, 8192.0f, s_tris, s_count));
    CHECK(m.on_ground && fabsf(m.feet.z - 1.0f) < 0.01f);
    s_count = 0;
    mover_init(&m, p(0, 0, 120), k_half);
    CHECK(!down(&m, 8192.0f, s_tris, s_count)); /* nothing below */
    CHECK(!m.on_ground && m.feet.z == 120.0f);
}

/* MovementSolver::traceDown with a creature's box, its center off its
 * origin: the box lands, and the origin goes where the box puts it, unless
 * the thin line down from the origin itself meets something more than 35
 * away from there. */
static void test_traced_down_with_an_offset_box(void)
{
    V3 out;
    bool on_slope;
    s_count = 0;
    floor_at(0, -1000, 1000);
    CHECK(mover_trace_down_box(p(20, 10, 30), p(0, 0, 30), p(0, 0, 120), 8192.0f, around(), s_tris,
                               s_count, &out, &on_slope));
    CHECK(fabsf(out.z - 1.0f) < 0.01f && out.x == 0.0f && !on_slope);
    /* a box whose center sits 15 up and 10 aside (a long creature turned) */
    CHECK(mover_trace_down_box(p(20, 10, 15), p(10, 0, 15), p(0, 0, 120), 8192.0f, around(), s_tris,
                               s_count, &out, &on_slope));
    CHECK(fabsf(out.z - 1.0f) < 0.01f);
    /* a ledge 20 high under the box's side, the floor under the origin:
     * the box rests on the ledge, within 35 of the line's floor */
    floor_at(20, 5, 1000);
    CHECK(mover_trace_down_box(p(20, 10, 15), p(10, 0, 15), p(0, 0, 120), 8192.0f, around(), s_tris,
                               s_count, &out, &on_slope));
    CHECK(fabsf(out.z - 21.0f) < 0.01f);
    /* a ledge 50 high: more than 35 above where the line meets the floor,
     * so the origin goes down the line (OpenMW's broken door spots) */
    s_count = 0;
    floor_at(0, -1000, 1000);
    floor_at(50, 5, 1000);
    CHECK(mover_trace_down_box(p(20, 10, 15), p(10, 0, 15), p(0, 0, 120), 8192.0f, around(), s_tris,
                               s_count, &out, &on_slope));
    CHECK(fabsf(out.z - 1.0f) < 0.01f);
    s_count = 0;
    CHECK(!mover_trace_down_box(p(20, 10, 15), p(0, 0, 15), p(0, 0, 120), 8192.0f, around(), s_tris,
                                s_count, &out, &on_slope)); /* nothing below */
}

/* The thin line down meets its own list (the land split as Bullet's rays
 * split it), not the box's: more than 35 below where the box lands, the
 * feet go to where the line meets. */
static void test_traced_down_line_has_its_own_list(void)
{
    s_count = 0;
    floor_at(0, -1000, 1000);
    PhysTri line[2];
    line[0] = (PhysTri){ { p(-1000, -1000, -50), p(1000, -1000, -50), p(1000, 1000, -50) } };
    line[1] = (PhysTri){ { p(-1000, -1000, -50), p(1000, 1000, -50), p(-1000, 1000, -50) } };
    Mover m;
    mover_init(&m, p(0, 0, 120), k_half);
    CHECK(down(&m, 8192.0f, line, 2));
    CHECK(m.on_ground && fabsf(m.feet.z - -49.0f) < 0.01f);
    mover_init(&m, p(0, 0, 120), k_half);
    CHECK(down(&m, 8192.0f, line, 0)); /* the line meets nothing */
    CHECK(m.on_ground && fabsf(m.feet.z - 1.0f) < 0.01f);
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
        walk(&m, -200, 0);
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
        walk(&m, 200, 0);
        fell |= !m.on_ground;
    }
    CHECK(fell);
    CHECK(m.on_ground && fabsf(m.feet.z - 1.0f) < 0.5f);
    CHECK(m.feet.x > 400.0f);
}

/* Ground exactly as far down as OpenMW looks for it after a step (62 + 2
 * past the feet) isn't found: a touch only at the very end of a trace isn't
 * a hit (Bullet's). The player falls, as in OpenMW, rather than snapping 63
 * down (tools/physref's "ledge down 63"). */
static void test_ledge_just_past_stepping_down(void)
{
    s_count = 0;
    floor_at(0, -1000, 100);
    wall_x(100, -63, 0);
    floor_at(-63, 100, 2000);
    Mover m;
    mover_init(&m, p(0, 0, 1), k_half);
    run(&m, 0, 0, 0.2f);
    CHECK(m.on_ground);
    float lowest_drop = 0.0f, z = m.feet.z;
    for (int i = 0; i < 90; i++) {
        walk(&m, 300, 0);
        lowest_drop = fmaxf(lowest_drop, z - m.feet.z);
        z = m.feet.z;
    }
    CHECK(lowest_drop < 30.0f); /* fell over a few steps, never 63 at once */
    CHECK(m.on_ground && fabsf(m.feet.z + 62.0f) < 0.5f);

    /* The trace itself: touching only at its end is no hit. */
    Trace t;
    sweep_box(k_half, p(500, 0, 66.5f - 63.0f + 64.0f), p(500, 0, 66.5f - 63.0f), false,
              &around()->tris, &t);
    CHECK(!t.hit);
}

/* Placed on a slope too steep to stand on, OpenMW puts the feet where a
 * thin line straight down meets it (MovementSolver::traceDown), not where
 * the box first touches it, which is higher. */
static void test_traced_down_onto_a_steep_slope(void)
{
    s_count = 0;
    float a = 60.0f * 3.14159265f / 180.0f;
    /* rising along +x from (0, 0) */
    quad(p(0, -1000, 0), p(1000 * cosf(a), -1000, 1000 * sinf(a)),
         p(1000 * cosf(a), 1000, 1000 * sinf(a)), p(0, 1000, 0));
    Mover m;
    mover_init(&m, p(300, 0, 2000), k_half);
    CHECK(down(&m, 4000, s_tris, s_count));
    float surface = 300.0f * tanf(a);
    CHECK(fabsf(m.feet.z - (surface + 1.0f)) < 0.1f);
    CHECK(m.on_ground && m.on_slope);
    CHECK(fabsf(m.feet.x - 300.0f) < 0.001f);
}

/* An actor overlapping a wall is pushed out before it moves, as OpenMW's
 * unstuck does, and counts as standing while stuck; not trying to move, it
 * stays where it is. */
static void test_pushed_out_of_a_wall(void)
{
    s_count = 0;
    floor_at(0, -1000, 1000);
    quad(p(10, -200, 0), p(10, 200, 0), p(10, 200, 300), p(10, -200, 300));
    Mover m;
    mover_init(&m, p(0, 0, 1), k_half);
    m.on_ground = true;
    unstuck(&m, p(0, 0, 0));
    CHECK(m.feet.x == 0.0f && m.stuck_frames == 0); /* not moving: left alone */
    unstuck(&m, p(150, 20, 0));
    CHECK(m.stuck_frames == 1);
    CHECK(fabsf(m.feet.x + 19.2f) < 0.01f); /* 29 - 10 out, and the margin */
    BoxContacts c;
    box_contacts(k_half, p(m.feet.x, m.feet.y, m.feet.z + k_half.z), p(150, 20, 0), &around()->tris,
                 &c);
    CHECK(c.distance == 0.0f); /* out */
    move(&m, p(150, 20, 0));
    CHECK(m.on_ground && !m.on_slope); /* stuck counts as standing */
    unstuck(&m, p(150, 20, 0));
    CHECK(m.stuck_frames == 0); /* free again */
}

static void test_box_trace(void)
{
    s_count = 0;
    floor_at(0, -1000, 1000);
    Trace t;
    sweep_box(k_half, p(0, 0, 166.5f), p(0, 0, -33.5f), false, &around()->tris, &t);
    CHECK(t.hit);
    CHECK(fabsf(t.fraction - 0.5f) < 0.001f); /* 100 down to touch, of 200 */
    CHECK(fabsf(t.end.z - 66.5f) < 0.01f);
    CHECK(t.normal.z > 0.99f);
    sweep_box(k_half, p(0, 0, 166.5f), p(0, 0, 216.5f), false, &around()->tris, &t);
    CHECK(!t.hit && t.fraction == 1.0f); /* moving away */
    /* Sideways along the floor, just touching it: nothing stops it. */
    sweep_box(k_half, p(0, 0, 66.5f), p(100, 0, 66.5f), false, &around()->tris, &t);
    CHECK(!t.hit);
    /* A wall: the box's side touches it, a half width away. */
    wall_x(200, -10, 300);
    sweep_box(k_half, p(0, 0, 100), p(400, 0, 100), false, &around()->tris, &t);
    CHECK(t.hit && fabsf(t.end.x - (200.0f - 29.0f)) < 0.01f && t.normal.x < -0.99f);
}

/* Two triangles met at the same time: the later one in the list counts, as
 * Bullet keeps the last triangle it meets at the same fraction. Two pieces
 * of a level floor, one under each side of the box. */
static void test_box_trace_tie(void)
{
    const PhysTri west = { { p(-10, -100, 0), p(-10, 100, 0), p(-200, 0, 0) } };
    const PhysTri east = { { p(10, -100, 0), p(200, 0, 0), p(10, 100, 0) } };
    PhysTri both[2] = { west, east };
    const PhysTris pair = { both, 2, k_middle, NULL, 0 };
    Trace t;
    sweep_box(k_half, p(0, 0, 200), p(0, 0, 0), false, &pair, &t);
    CHECK(t.hit && t.point.x > 5.0f); /* on the east one */
    both[0] = east;
    both[1] = west;
    sweep_box(k_half, p(0, 0, 200), p(0, 0, 0), false, &pair, &t);
    CHECK(t.hit && t.point.x < -5.0f);
}

/* Counts what's asked of Bullet (the linker's --wrap, tests/host/Makefile). */
static int s_casts;
bool __real_bullet_cast(V3 half, const double from[3], const double to[3], const double center[3],
                        const double tri[3][3], BulletHit *out);
bool __wrap_bullet_cast(V3 half, const double from[3], const double to[3], const double center[3],
                        const double tri[3][3], BulletHit *out);
bool __wrap_bullet_cast(V3 half, const double from[3], const double to[3], const double center[3],
                        const double tri[3][3], BulletHit *out)
{
    s_casts++;
    return __real_bullet_cast(half, from, to, center, tri, out);
}

/* Inside a plant: a hundred leaves through the box. The last one in the way
 * is the answer (as in Bullet, all of them being met at the start), and the
 * others aren't asked about: each costs Bullet's slow search for a depth. */
static void test_inside_many(void)
{
    s_count = 0;
    for (int i = 0; i < 100; i++) {
        float x = -20.0f + 0.4f * (float)i;
        s_tris[s_count++] = (PhysTri){ { p(x, -60, 20), p(x, 60, 20), p(x, 0, 120) } };
    }
    Trace t;
    s_casts = 0;
    sweep_box(k_half, p(0, 0, 66.5f), p(4, 0, 66.5f), false, &around()->tris, &t);
    CHECK(t.hit && t.fraction == 0.0f && t.normal.x < -0.99f);
    CHECK(fabsf(t.point.x - 19.6f) < 0.1f); /* the last leaf */
    CHECK(s_casts < 5);
}

/* The first 2.1 units on their own find the same as the whole way, near or
 * far (ActorTracer::doTrace's short trace). */
static void test_short_first(void)
{
    s_count = 0;
    floor_at(0, -1000, 1000);
    for (float z = 67.0f; z < 100.0f; z += 0.7f) {
        Trace whole, first;
        sweep_box(k_half, p(0, 0, z), p(3, 0, z - 62.0f), false, &around()->tris, &whole);
        sweep_box(k_half, p(0, 0, z), p(3, 0, z - 62.0f), true, &around()->tris, &first);
        CHECK(whole.hit && first.hit && fabsf(whole.fraction - first.fraction) < 1e-5f);
        CHECK(fabsf(first.end.z - whole.end.z) < 1e-3f && first.normal.z > 0.99f);
    }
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
        walk(&m, vx, vy);
        float below = m.feet.z - land(m.feet.x, m.feet.y);
        if (below < lowest)
            lowest = below;
    }
    printf("  hills: lowest the feet got, against the land: %.2f\n", lowest);
    CHECK(lowest > -2.0f);
}

/* A room built as Morrowind's interiors are: floor pieces 256 units across,
 * each its own model, so their edges don't quite meet (up to 0.3 units
 * apart, a little higher or lower), with walls round it and crates (one low
 * enough to step onto, one not). */
static PhysTri s_room[MAX_TRIS];
static int s_room_count;

static void room_quad(V3 a, V3 b, V3 c, V3 d, bool flip)
{
    if (s_room_count + 2 > MAX_TRIS)
        return;
    if (flip) {
        s_room[s_room_count++] = (PhysTri){ { a, b, d } };
        s_room[s_room_count++] = (PhysTri){ { b, c, d } };
    } else {
        s_room[s_room_count++] = (PhysTri){ { a, b, c } };
        s_room[s_room_count++] = (PhysTri){ { a, c, d } };
    }
}

static void crate(float x, float y, float size, float height)
{
    float x0 = x - size, x1 = x + size, y0 = y - size, y1 = y + size;
    room_quad(p(x0, y0, height), p(x1, y0, height), p(x1, y1, height), p(x0, y1, height), false);
    room_quad(p(x0, y0, 0), p(x1, y0, 0), p(x1, y0, height), p(x0, y0, height), false);
    room_quad(p(x0, y1, 0), p(x1, y1, 0), p(x1, y1, height), p(x0, y1, height), false);
    room_quad(p(x0, y0, 0), p(x0, y1, 0), p(x0, y1, height), p(x0, y0, height), false);
    room_quad(p(x1, y0, 0), p(x1, y1, 0), p(x1, y1, height), p(x1, y0, height), false);
}

static void room_of_pieces(void)
{
    s_room_count = 0;
    unsigned seed = 11;
    for (int qy = -4; qy < 4; qy++)
        for (int qx = -4; qx < 4; qx++) {
            seed = seed * 1103515245u + 12345u;
            float gap = ((float)((seed >> 8) & 255) / 255.0f - 0.5f) * 0.6f; /* -0.3..0.3 */
            float z = ((float)((seed >> 16) & 255) / 255.0f - 0.5f) * 0.6f;
            float x0 = qx * 256.0f + gap, y0 = qy * 256.0f + gap;
            float x1 = x0 + 256.0f - gap, y1 = y0 + 256.0f - gap;
            room_quad(p(x0, y0, z), p(x1, y0, z), p(x1, y1, z), p(x0, y1, z), (qx + qy) & 1);
        }
    float e = 1024.0f, h = 400.0f;
    room_quad(p(-e, -e, 0), p(e, -e, 0), p(e, -e, h), p(-e, -e, h), false);
    room_quad(p(-e, e, 0), p(e, e, 0), p(e, e, h), p(-e, e, h), false);
    room_quad(p(-e, -e, 0), p(-e, e, 0), p(-e, e, h), p(-e, -e, h), false);
    room_quad(p(e, -e, 0), p(e, e, 0), p(e, e, h), p(e, -e, h), false);
    crate(300, 300, 40, 30);   /* stepped onto */
    crate(-300, 200, 40, 50);  /* too high: walked round */
    crate(-200, -400, 60, 25); /* stepped onto */
}

/* As the Wii walks: the triangles are moved to be relative to the feet
 * every frame (scene/player.c), so their numbers stay small. */
static void step_from_feet(Mover *m, V3 *feet, float vx, float vy)
{
    s_count = 0;
    for (int i = 0; i < s_room_count; i++) {
        PhysTri t = s_room[i];
        for (int k = 0; k < 3; k++) {
            t.v[k].x -= feet->x;
            t.v[k].y -= feet->y;
            t.v[k].z -= feet->z;
        }
        s_tris[s_count++] = t;
    }
    m->feet = p(0, 0, 0);
    walk(m, vx, vy);
    feet->x += m->feet.x;
    feet->y += m->feet.y;
    feet->z += m->feet.z;
}

static void test_room_of_pieces(void)
{
    room_of_pieces();
    V3 feet = p(10, 10, 60);
    Mover m;
    mover_init(&m, p(0, 0, 0), k_half);
    unsigned seed = 5;
    float lowest = 1e9f, airborne = 0.0f, longest = 0.0f;
    for (int i = 0; i < 60 * 120; i++) {
        if (i % 50 == 0)
            seed = seed * 1103515245u + 12345u;
        float angle = (float)(seed >> 16) / 65536.0f * 6.2831853f;
        float speed = (seed & 1) ? 252.0f : 140.0f;
        step_from_feet(&m, &feet, sinf(angle) * speed, cosf(angle) * speed);
        if (feet.z < lowest)
            lowest = feet.z;
        airborne = m.on_ground ? 0.0f : airborne + 1.0f / 60.0f;
        if (i > 60 && airborne > longest)
            longest = airborne;
    }
    printf("  room of pieces: lowest the feet got %.2f, longest off the ground %.2f s\n", lowest,
           longest);
    CHECK(lowest > -1.0f); /* never through the floor */
    CHECK(longest < 0.5f); /* only off the crates' edges, never falling */
    CHECK(fabsf(feet.x) < 1000.0f && fabsf(feet.y) < 1000.0f); /* never through the walls */
}

/* OpenMW's jumps for a fresh character (Acrobatics 5, full fatigue): 289
 * units a second up, standing; running, 204 up and 204 along, with the
 * stick's movement in the air on top. */
/* OpenMW caps the fall at Constants::MaxFallSpeed: 4005.5 a second,
 * reached after about 6.4 s of gravity. */
static void test_fall_speed(void)
{
    s_count = 0;
    Mover m;
    mover_init(&m, p(0, 0, 100000), k_half);
    float before = m.feet.z;
    for (int i = 0; i < 600; i++) /* 10 s */
        walk(&m, 0, 0);
    CHECK(fabsf(m.inertia.z - MOVER_MAX_FALL) < 0.01f);
    before = m.feet.z;
    walk(&m, 0, 0);
    CHECK(fabsf((before - m.feet.z) - 4005.5f / 60.0f) < 0.5f); /* no faster */
}

static void test_jumps(void)
{
    s_count = 0;
    floor_at(0, -2000, 2000);
    Mover m;
    mover_init(&m, p(0, 0, 1), k_half);
    run(&m, 0, 0, 0.5f);
    CHECK(m.on_ground);

    float peak = 0.0f, air = 0.0f;
    move(&m, p(0, 0, 289.0f));
    for (int i = 0; i < 120 && !m.on_ground; i++) {
        air += 1.0f / 60.0f;
        if (m.feet.z > peak)
            peak = m.feet.z;
        walk(&m, 0, 0);
    }
    printf("  standing jump: %.1f high, %.2f s in the air\n", peak, air);
    CHECK(peak > 60.0f && peak < 72.0f); /* 289^2 / (2 x 627) = 67 */
    CHECK(m.on_ground && air > 0.8f && air < 1.0f);
    CHECK(fabsf(m.feet.x) < 0.01f && fabsf(m.feet.z - 1.0f) < 0.5f);

    /* Running: 204 up and along, then the stick at 132 in the air. */
    m.feet = p(0, 0, 1);
    move(&m, p(204.0f, 0, 204.0f));
    for (int i = 0; i < 120 && !m.on_ground; i++)
        walk(&m, 132.0f, 0);
    printf("  running jump: %.0f along\n", m.feet.x);
    CHECK(m.on_ground && m.feet.x > 200.0f && m.feet.x < 240.0f); /* 336 x 0.65 s */

    /* A standing jump gets onto a box too high to step onto (50). */
    s_count = 0;
    floor_at(0, -2000, 2000);
    quad(p(40, -100, 50), p(200, -100, 50), p(200, 100, 50), p(40, 100, 50));
    quad(p(40, -100, 0), p(40, 100, 0), p(40, 100, 50), p(40, -100, 50));
    mover_init(&m, p(0, 0, 1), k_half);
    run(&m, 0, 0, 0.5f);
    move(&m, p(0, 0, 289.0f));
    run(&m, 140.0f, 0, 1.0f);
    CHECK(m.on_ground && m.feet.z > 49.0f && m.feet.x > 70.0f);
}

/* Steps among the floor triangles and one other actor's box. */
static void run_among(Mover *m, const PhysBox *box, float vx, float vy, float seconds)
{
    PhysWorld world = { { s_tris, s_count, k_middle, NULL, 0 }, box, 1 };
    for (float t = 0.0f; t < seconds; t += 1.0f / 60.0f) {
        unstuck(m, p(vx, vy, 0));
        mover_move(m, p(vx, vy, 0), p(vx, vy, 0), 1.0f / 60.0f, &world);
    }
}

static void test_actors(void)
{
    Mover m;
    s_count = 0;
    floor_at(0, -2000, 2000);

    /* A rat's box, 30 high: a wall that low is stepped onto, an actor isn't. */
    PhysBox rat = { p(200, 0, 16), p(20, 20, 15) };
    mover_init(&m, p(0, 0, 1), k_half);
    run(&m, 0, 0, 0.5f);
    run_among(&m, &rat, 150.0f, 0, 2.0f);
    CHECK(m.on_ground && fabsf(m.feet.z - 1.0f) < 0.5f);
    CHECK(m.feet.x < 200.0f - 49.0f && m.feet.x > 200.0f - 50.0f);

    /* Pressing into it at an angle slides along its side. */
    mover_init(&m, p(0, -30, 1), k_half);
    run(&m, 0, 0, 0.5f);
    run_among(&m, &rat, 150.0f, 20.0f, 2.0f);
    CHECK(m.feet.x < 151.0f && m.feet.y > 0.0f);

    /* Dropped onto a guar's back: it holds the body up without being
     * ground; walking off, it falls to the floor. */
    PhysBox guar = { p(0, 0, 60), p(60, 60, 60) };
    mover_init(&m, p(0, 0, 200), k_half);
    run_among(&m, &guar, 0, 0, 2.0f);
    CHECK(!m.on_ground && fabsf(m.feet.z - 121.0f) < 1.0f);
    run_among(&m, &guar, 150.0f, 0, 2.0f);
    CHECK(m.on_ground && m.feet.z < 2.0f && m.feet.x > 89.0f);

    /* Started overlapping one: free to walk away from its middle, stopped
     * walking towards it, sideways too. */
    PhysBox near = { p(40, 0, 66.5f), k_half };
    mover_init(&m, p(0, 0, 1), k_half);
    run(&m, 0, 0, 0.5f);
    run_among(&m, &near, -150.0f, 0, 1.0f);
    CHECK(m.feet.x < -140.0f);
    mover_init(&m, p(0, 0, 1), k_half);
    run(&m, 0, 0, 0.5f);
    run_among(&m, &near, 150.0f, 0, 1.0f);
    CHECK(m.feet.x <= 0.0f && m.feet.x > -20.0f); /* eased back off it a little */
    run_among(&m, &near, 0, 150.0f, 1.0f);
    CHECK(m.feet.y > 140.0f);
}

/* A second of steps, looking down by pitch. */
static void steer(Mover *m, V3 movement, float yaw, float pitch, float seconds)
{
    V3 level = mover_steer(movement, yaw, 0.0f), steered = mover_steer(movement, yaw, pitch);
    for (float t = 0.0f; t < seconds; t += 1.0f / 60.0f) {
        unstuck(m, steered);
        mover_move(m, level, steered, 1.0f / 60.0f, around());
    }
}

static bool near_to(V3 a, V3 b, float within)
{
    return fabsf(a.x - b.x) < within && fabsf(a.y - b.y) < within && fabsf(a.z - b.z) < within;
}

static void test_steer(void)
{
    const float quarter = (float)M_PI / 2.0f, third = (float)M_PI / 3.0f;
    CHECK(near_to(mover_steer(p(1, 2, 3), 0, 0), p(1, 2, 3), 1e-6f));
    /* Clockwise: facing east, forward is +x and the right side -y. */
    CHECK(near_to(mover_steer(p(1, 2, 3), quarter, 0), p(2, -1, 3), 1e-5f));
    /* Down by pitch, whichever way it faces; to the side stays level. */
    CHECK(near_to(mover_steer(p(0, 2, 0), 0, third), p(0, 1, -2 * sinf(third)), 1e-5f));
    CHECK(near_to(mover_steer(p(0, 2, 0), quarter, -third), p(1, 0, 2 * sinf(third)), 1e-5f));
    CHECK(near_to(mover_steer(p(5, 0, 0), 0, third), p(5, 0, 0), 1e-5f));
}

static void test_swims(void)
{
    s_count = 0;
    floor_at(-500, -2000, 2000);
    Mover m;
    mover_init(&m, p(0, 0, -300), k_half);
    CHECK(!mover_swims(&m)); /* dry until it's told */
    mover_water(&m, 0.0f, k_half.z, 0.9f);
    const float level = -2.0f * 66.5f * 0.9f; /* its feet, with 0.9 of it under */
    CHECK(fabsf(m.swim_level - level) < 1e-3f && mover_swims(&m));

    /* It neither sinks nor rises by itself. */
    steer(&m, p(0, 0, 0), 0, 0, 1.0f);
    CHECK(near_to(m.feet, p(0, 0, -300), 1e-3f) && !m.on_ground && m.inertia.z == 0.0f);
    /* It goes where it looks. */
    steer(&m, p(0, 200, 0), 0, 0.5f, 0.5f);
    CHECK(near_to(m.feet, p(0, 100 * cosf(0.5f), -300 - 100 * sinf(0.5f)), 4.0f));
    /* Up to the swim level, and along under it: not out into the air. */
    float y = m.feet.y;
    steer(&m, p(0, 200, 0), 0, -1.0f, 3.0f);
    CHECK(m.feet.z < level && m.feet.z > level - 4.0f && m.feet.y > y + 200.0f);
    CHECK(mover_swims(&m) && m.inertia.z == 0.0f);
    /* Down to the bottom, and along over it. */
    y = m.feet.y;
    steer(&m, p(0, 200, 0), 0, 1.0f, 4.0f);
    CHECK(m.feet.z > -500.0f && m.feet.z < -499.0f && m.feet.y > y + 300.0f);

    /* From the air it falls in, and stops as it's under. */
    mover_init(&m, p(0, 0, 400), k_half);
    mover_water(&m, 0.0f, k_half.z, 0.9f);
    steer(&m, p(0, 0, 0), 0, 0, 0.5f);
    CHECK(m.inertia.z < -250.0f && !mover_swims(&m));
    steer(&m, p(0, 0, 0), 0, 0, 2.0f);
    CHECK(mover_swims(&m) && m.inertia.z == 0.0f && m.feet.z > level - 20.0f);
}

/* A ramp out of the water, and steps out of it: whoever can walk gets
 * out; a fish doesn't. */
static void test_swims_ashore(void)
{
    for (int kind = 0; kind < 4; kind++) {
        const bool fish = (kind & 1) != 0, steps = (kind & 2) != 0;
        s_count = 0;
        floor_at(-200, -2000, 0);
        if (steps) {
            for (int i = 0; i < 20; i++) {
                float x = 32.0f * (float)i, z = -200.0f + 16.0f * (float)i;
                wall_x(x, z, z + 16);
                floor_at(z + 16, x, x + 32);
            }
            floor_at(120, 640, 2000);
        } else {
            quad(p(0, -1000, -200), p(600, -1000, 100), p(600, 1000, 100), p(0, 1000, -200));
            floor_at(100, 600, 2000);
        }
        const V3 half = fish ? p(20, 20, 15) : k_half;
        Mover m;
        mover_init(&m, p(-200, 0, -199), half);
        mover_water(&m, 0.0f, half.z, 0.9f);
        m.only_swims = fish;
        steer(&m, p(0, 200, 0), (float)M_PI / 2.0f, 0, 6.0f);
        if (fish) {
            CHECK(mover_swims(&m) && m.feet.z + 2.0f * half.z < 1.0f && m.feet.x > 200.0f);
        } else {
            CHECK(m.on_ground && !mover_swims(&m) && m.feet.x > 700.0f);
        }
    }
}

static void test_flies(void)
{
    s_count = 0;
    floor_at(0, -2000, 2000);
    wall_x(500, 0, 200);
    const float east = (float)M_PI / 2.0f;
    Mover m;
    mover_init(&m, p(0, 0, 100), k_half);
    m.flies = true;
    /* Nothing pulls it down, and it goes where it looks. */
    steer(&m, p(0, 0, 0), 0, 0, 2.0f);
    CHECK(near_to(m.feet, p(0, 0, 100), 1e-3f) && !m.on_ground);
    steer(&m, p(0, 300, 0), east, 0, 1.0f);
    CHECK(fabsf(m.feet.x - 300.0f) < 6.0f && fabsf(m.feet.z - 100.0f) < 1e-3f);
    /* A wall stops it, until it looks up over it. */
    steer(&m, p(0, 300, 0), east, 0, 2.0f);
    CHECK(m.feet.x < 471.0f && fabsf(m.feet.z - 100.0f) < 1.0f);
    steer(&m, p(0, 300, 0), east, -0.8f, 1.5f);
    CHECK(m.feet.x > 540.0f && m.feet.z > 200.0f);
    /* Over the floor it isn't put down on it, as one that walks is. */
    m.feet = p(800, 0, 20);
    steer(&m, p(0, 100, 0), east, 0, 1.0f);
    CHECK(fabsf(m.feet.z - 20.0f) < 1e-3f);
    /* Nor does the water stop it, either way. */
    mover_water(&m, 300.0f, k_half.z, 0.9f);
    steer(&m, p(0, 300, 0), 0, -1.2f, 3.0f);
    CHECK(m.feet.z > 600.0f && m.inertia.z == 0.0f);
}

int main(void)
{
    test_actors();
    test_steer();
    test_swims();
    test_swims_ashore();
    test_flies();
    test_box_trace();
    test_box_trace_tie();
    test_inside_many();
    test_short_first();
    test_ray();
    test_traced_down();
    test_traced_down_with_an_offset_box();
    test_traced_down_line_has_its_own_list();
    test_falls_onto_a_floor();
    test_wall_stops_and_slides();
    test_climbs_stairs();
    test_too_high_to_step();
    test_walks_down_stairs_on_the_ground();
    test_slopes();
    test_walks_off_a_ledge();
    test_placed_under_a_floor_lands_on_it();
    test_never_under_the_land();
    test_room_of_pieces();
    test_jumps();
    test_fall_speed();
    test_ledge_just_past_stepping_down();
    test_traced_down_onto_a_steep_slope();
    test_pushed_out_of_a_wall();
    if (s_failures) {
        fprintf(stderr, "mover: %d checks failed\n", s_failures);
        return 1;
    }
    printf("mover: all tests passed\n");
    return 0;
}

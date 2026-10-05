#include <math.h>
#include <stddef.h>

#include "physics/mover.h"

/* The cosine of MOVER_MAX_SLOPE (46 degrees). */
#define COS_MAX_SLOPE 0.6946584f
/* For sweep_move(): nothing slides as a wall. */
#define NO_WALLS -2.0f
/* The body (the ellipsoid) floats this high above the feet, so anything
 * lower passes under it: the ground probe steps the feet up onto it. */
#define LIFT MOVER_STEP_UP
/* OpenMW's player is about 133 units tall. */
#define HEIGHT 133.0f
/* The ground probe: a ball this big under the body's middle, so standing on
 * an edge holds until the middle is this far past it. */
#define PROBE_RADIUS 12.0f
/* Ground this much above the feet that can't be stood on stops the walk. */
#define RISE 1.0f

void mover_init(Mover *m, V3 feet)
{
    m->feet = feet;
    m->fall = 0.0f;
    m->on_ground = false;
    /* OpenMW's player box: half extents about 29.3 x 28.5 x 66.5. */
    m->body.radii.x = 29.0f;
    m->body.radii.y = 29.0f;
    m->body.radii.z = (HEIGHT - LIFT) * 0.5f;
}

bool mover_walkable(V3 normal)
{
    return normal.z > COS_MAX_SLOPE;
}

static V3 up(float z)
{
    V3 v = { 0.0f, 0.0f, z };
    return v;
}

static const SweepBody k_probe = { { PROBE_RADIUS, PROBE_RADIUS, PROBE_RADIUS } };

/* The body's middle for feet at feet. */
static V3 body_center(const Mover *m, V3 feet)
{
    feet.z += LIFT + m->body.radii.z;
    return feet;
}

typedef struct Ground {
    bool found;    /* something within reach */
    bool standing; /* ...that can be stood on */
    float z;       /* where the feet would be on it */
} Ground;

/* Where the feet stand on a touch: the probe's bottom, or the edge it
 * rests on (a step's edge touching the probe's side: the feet go up onto
 * the step, or stay on it, while the middle is near enough). */
static float stand_z(float probe_bottom, const SweepContact *c)
{
    return fmaxf(probe_bottom, c->point.z);
}

/* The ground under feet (x, y), from the body's bottom (LIFT above top_z)
 * down to depth below top_z. */
static Ground find_ground(V3 feet, float top_z, float depth, const PhysTri *tris, int count)
{
    Ground g = { 0 };
    V3 start = { feet.x, feet.y, top_z + LIFT + PROBE_RADIUS };
    float reach = LIFT + depth;
    SweepContact c;
    float t = sweep_cast(&k_probe, start, up(-reach), tris, count, &c);
    if (!c.hit)
        return g;
    g.found = true;
    g.z = stand_z(start.z - t * reach - PROBE_RADIUS, &c);
    g.standing = mover_walkable(c.face);
    return g;
}

void mover_step(Mover *m, float vx, float vy, float dt, const PhysTri *tris, int count)
{
    /* Across: the body slides along walls; what's too steep to stand on
     * counts as a wall, so walking can't ride up it. */
    V3 center = body_center(m, m->feet);
    V3 move = { vx * dt, vy * dt, 0.0f };
    if (move.x != 0.0f || move.y != 0.0f)
        sweep_move(&m->body, &center, move, COS_MAX_SLOPE, tris, count, NULL);
    V3 feet = { center.x, center.y, m->feet.z };

    if (m->on_ground) {
        /* The feet follow the ground: up steps the body floats over, down
         * stairs and slopes within MOVER_STEP_DOWN. */
        Ground g = find_ground(feet, m->feet.z, MOVER_STEP_DOWN, tris, count);
        if (g.found && g.standing) {
            feet.z = g.z;
            m->fall = 0.0f;
        } else if (g.found && g.z > m->feet.z + RISE) {
            feet = m->feet; /* a slope too steep to walk up */
        } else {
            m->on_ground = false; /* walked off an edge, or onto a steep slope */
        }
    }

    if (!m->on_ground) {
        m->fall -= MOVER_GRAVITY * dt;
        if (m->fall < -MOVER_MAX_FALL)
            m->fall = -MOVER_MAX_FALL;
        float dz = m->fall * dt;
        if (dz > 0.0f) {
            V3 c = body_center(m, feet);
            SweepContact hit;
            sweep_move(&m->body, &c, up(dz), NO_WALLS, tris, count, &hit);
            feet.z = c.z - LIFT - m->body.radii.z;
            if (hit.hit && hit.normal.z < -0.5f)
                m->fall = 0.0f; /* a ceiling */
        } else {
            /* The probe falls, sliding down what's too steep to stand on;
             * the body follows it across, staying out of walls. It starts
             * a step above the feet, as the body floats, so feet a little
             * under a floor or a slope (placed there, or after a slide)
             * land on it rather than fall through. */
            V3 probe = { feet.x, feet.y, feet.z + LIFT + PROBE_RADIUS };
            SweepContact hit;
            sweep_move(&k_probe, &probe, up(dz - LIFT), NO_WALLS, tris, count, &hit);
            V3 c = body_center(m, feet);
            V3 shift = { probe.x - feet.x, probe.y - feet.y, 0.0f };
            if (shift.x != 0.0f || shift.y != 0.0f)
                sweep_move(&m->body, &c, shift, COS_MAX_SLOPE, tris, count, NULL);
            feet.x = c.x;
            feet.y = c.y;
            feet.z = probe.z - PROBE_RADIUS;
            if (hit.hit && mover_walkable(hit.face)) {
                feet.z = stand_z(feet.z, &hit);
                m->on_ground = true;
                m->fall = 0.0f;
            }
        }
    }
    m->feet = feet;
}

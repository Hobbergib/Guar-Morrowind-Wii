/* A port of OpenMW's MovementSolver::move and Stepper::step
 * (apps/openmw/mwphysics/movementsolver.cpp, stepper.cpp), as the header
 * says. The comments are OpenMW's where they explain a step. */
#include <math.h>
#include <stdbool.h>
#include <stddef.h>

#include "core/fpu.h"
#include "physics/mover.h"
#include "physics/ray.h"

#define COS_MAX_SLOPE    0.6946584f /* cos(46 degrees) */
#define COLLISION_MARGIN 0.2f       /* sCollisionMargin */
#define GROUND_OFFSET    1.0f       /* sGroundOffset */
#define MIN_STEP         10.0f      /* sMinStep: tiny unwalkable slopes */
#define MIN_STEP2        20.0f      /* sMinStep2: shorter but wider ones */
#define MAX_ITERATIONS   8          /* sMaxIterations */

typedef struct World {
    V3 half;
    const PhysWorld *around;
    V3 me; /* the box's center where it stands (its collision object) */
} World;

static V3 v3(float x, float y, float z)
{
    V3 v = { x, y, z };
    return v;
}

static V3 add(V3 a, V3 b)
{
    return v3(a.x + b.x, a.y + b.y, a.z + b.z);
}

static V3 sub(V3 a, V3 b)
{
    return v3(a.x - b.x, a.y - b.y, a.z - b.z);
}

static V3 scale(V3 a, float s)
{
    return v3(a.x * s, a.y * s, a.z * s);
}

static float dot(V3 a, V3 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static V3 cross(V3 a, V3 b)
{
    return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

static float length2(V3 a)
{
    return dot(a, a);
}

static V3 normalized(V3 a)
{
    float l = fpu_sqrtf(dot(a, a));
    return l > 0.0f ? scale(a, 1.0f / l) : a;
}

/* What's left of v off the plane with normal n (OpenMW's reject()). */
static V3 reject(V3 v, V3 n)
{
    return sub(v, scale(n, dot(v, n)));
}

/* v along a unit axis (OpenMW's project()). */
static V3 project(V3 v, V3 axis)
{
    return scale(axis, dot(v, axis));
}

/* ActorTracer::doTrace. short_first: sweep_box's, passed where OpenMW
 * passes that the actor is on the ground. */
static void trace(const World *w, V3 from, V3 to, bool short_first, Trace *t)
{
    const PhysWorld *a = w->around;
    sweep_box(w->half, from, to, short_first, &a->tris, t);
    if (!a->actor_count)
        return;
    const V3 o = a->tris.origin;
    sweep_actors(w->half, sub(w->me, o), sub(from, o), sub(to, o), a->actors, a->actor_count, t);
    if (t->actor)
        t->end = t->point = add(scale(sub(to, from), t->fraction), from);
}

bool mover_walkable(V3 normal)
{
    return normal.z > COS_MAX_SLOPE;
}

void mover_init(Mover *m, V3 feet, V3 half)
{
    m->feet = feet;
    m->half = half;
    m->inertia = v3(0, 0, 0);
    m->on_ground = false;
    m->on_slope = false;
    m->stuck_frames = 0;
    m->last_stuck = v3(0, 0, 0);
    m->water = m->swim_level = MOVER_DRY;
    m->flies = m->only_swims = false;
}

void mover_water(Mover *m, float water, float half_height, float swim_height)
{
    m->water = water;
    m->swim_level = water - half_height * 2.0f * swim_height;
}

bool mover_swims(const Mover *m)
{
    return m->feet.z < m->swim_level;
}

V3 mover_steer(V3 v, float yaw, float pitch)
{
    if (pitch != 0.0f) {
        float s = sinf(pitch), c = cosf(pitch);
        v = v3(v.x, v.y * c + v.z * s, v.z * c - v.y * s);
    }
    float s = sinf(yaw), c = cosf(yaw);
    return v3(v.x * c + v.y * s, v.y * c - v.x * s, v.z);
}

/* What unstuck learns with the box pushed by delta from reference: *at is
 * where that puts it (addMarginToDelta: a push goes the collision margin
 * further). */
static void pushed(const Mover *m, V3 reference, const double delta[3], V3 velocity,
                   const PhysWorld *w, V3 *at, BoxContacts *out)
{
    double push[3] = { delta[0], delta[1], delta[2] };
    double far2 = delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2];
    if (far2 != 0.0) {
        double by = 1.0 / sqrt(far2);
        for (int k = 0; k < 3; k++)
            push[k] += delta[k] * by * COLLISION_MARGIN;
    }
    *at = add(reference, v3((float)push[0], (float)push[1], (float)push[2]));
    box_contacts(m->half, *at, velocity, &w->tris, out);
}

void mover_unstuck(Mover *m, V3 steered, const PhysWorld *world)
{
    /* No AI nor player attempted to move: the position is assumed correct. */
    if (length2(steered) == 0.0f)
        return;
    if (m->stuck_frames >= 10) {
        if (length2(sub(m->last_stuck, m->feet)) < 100.0f)
            return;
        m->stuck_frames = 0;
        m->last_stuck = v3(0, 0, 0);
    }
    /* A 3D approximation of the movement, to judge the player's intent. */
    V3 velocity = steered;
    if (!m->on_ground || m->on_slope)
        velocity = add(velocity, m->inertia);
    const V3 up = v3(0, 0, m->half.z), reference = add(m->feet, up);
    const double none[3] = { 0, 0, 0 };
    V3 good;
    BoxContacts first, next;
    pushed(m, reference, none, velocity, world, &good, &first);
    if (!(first.distance < 0.0)) {
        m->stuck_frames = 0;
        m->last_stuck = v3(0, 0, 0);
        return;
    }
    m->stuck_frames++;
    m->last_stuck = m->feet;
    /* Try moving out by what the overlaps add up to, each axis no further
     * than the largest single push along it. */
    double delta[3] = { first.sum[0], first.sum[1], first.sum[2] };
    for (int k = 0; k < 3; k++)
        if (fabs(delta[k]) > first.max[k]) {
            double by = first.max[k] / fabs(delta[k]);
            for (int j = 0; j < 3; j++)
                delta[j] *= by;
        }
    /* Then only upwards by as much (fixes some bad coc floors), then by 10:
     * the first that leaves it less inside of things. */
    const double tries[3][3] = { { delta[0], delta[1], delta[2] },
                                 { 0, 0, fabs(delta[2]) },
                                 { 0, 0, 10.0 } };
    for (int i = 0; i < 3; i++) {
        pushed(m, reference, tries[i], velocity, world, &good, &next);
        if (next.distance > first.distance) {
            m->feet = sub(good, up);
            return;
        }
    }
}

/* Can't step down onto air, non-walkable slopes, or actors. */
static bool can_step_down(const Trace *t)
{
    return t->hit && t->normal.z > COS_MAX_SLOPE && !t->actor;
}

/* Stairstepping algorithms work by moving up to avoid the step, moving
 * forwards, then moving back down onto the ground. */
static bool step(const World *w, V3 *position, V3 *velocity, float *remaining, bool on_ground,
                 bool first_iteration)
{
    if (velocity->x == 0.0f && velocity->y == 0.0f)
        return false;

    Trace up;
    trace(w, *position, add(*position, v3(0, 0, MOVER_STEP_UP)), on_ground, &up);
    float up_distance;
    if (!up.hit)
        up_distance = MOVER_STEP_UP;
    else if (up.fraction * MOVER_STEP_UP > COLLISION_MARGIN)
        up_distance = up.fraction * MOVER_STEP_UP - COLLISION_MARGIN;
    else
        return false;

    V3 to_move = scale(*velocity, *remaining);
    V3 tracer_pos = add(*position, v3(0, 0, up_distance));
    V3 normal_move = to_move;
    float move_distance = fpu_sqrtf(length2(normal_move));
    normal_move = normalized(normal_move);

    /* Attempt 1: the move. Attempts 2 and 3, on the first bounce only,
     * fixed short moves: work-arounds for vanilla Morrowind's assets. */
    Trace tracer = { 0 }, down = { 0 };
    V3 dest = tracer_pos;
    float down_step = 0.0f;
    for (int attempt = 1; attempt <= 3; attempt++) {
        if (attempt == 1) {
            dest = add(tracer_pos, to_move);
        } else if (attempt == 2) {
            move_distance = MIN_STEP;
            dest = add(tracer_pos, scale(normal_move, MIN_STEP));
        } else {
            if (up_distance > MOVER_STEP_UP) {
                up_distance = MOVER_STEP_UP;
                tracer_pos = add(*position, v3(0, 0, up_distance));
            }
            move_distance = MIN_STEP2;
            dest = add(tracer_pos, scale(normal_move, MIN_STEP2));
        }

        trace(w, tracer_pos, dest, false, &tracer);
        if (tracer.hit) {
            /* Map against what we hit, minus the safety margin. */
            move_distance *= tracer.fraction;
            if (move_distance <= COLLISION_MARGIN)
                return false; /* didn't move enough to accomplish anything */
            move_distance -= COLLISION_MARGIN;
            dest = add(tracer_pos, scale(normal_move, move_distance));
            /* Safely eject from what we hit by the safety margin. */
            V3 away = add(dest, scale(tracer.normal, COLLISION_MARGIN * 2.0f));
            Trace temp;
            trace(w, dest, away, false, &temp);
            if (temp.fraction > 0.5f)
                dest = add(dest, scale(scale(tracer.normal, COLLISION_MARGIN),
                                       temp.fraction * 2.0f - 1.0f));
        }

        /* Don't step down below the original height on attempt 3. */
        down_step = attempt > 2 ? up_distance : move_distance + up_distance + MOVER_STEP_DOWN;
        trace(w, dest, add(dest, v3(0, 0, -down_step)), on_ground, &down);
        if (can_step_down(&down))
            break;
        /* Don't try attempt 3 after attempt 2 if the distance across was
         * rather large (gets the actor snug against a defective ledge). */
        if (attempt == 2 && move_distance > up_distance - down.fraction * down_step)
            return false;
        if (first_iteration && attempt < 3)
            continue;
        return false;
    }

    float down_distance = 0.0f;
    if (down.fraction * down_step > COLLISION_MARGIN)
        down_distance = down.fraction * down_step - COLLISION_MARGIN;
    if (down_distance - COLLISION_MARGIN - GROUND_OFFSET > up_distance && !on_ground)
        return false;

    V3 new_position = add(dest, v3(0, 0, -down_distance));
    if (length2(sub(*position, new_position)) < COLLISION_MARGIN * COLLISION_MARGIN)
        return false;

    if (tracer.hit) {
        V3 plane = tracer.normal;
        if (on_ground && !mover_walkable(plane) && plane.z != 0.0f) {
            plane.z = 0.0f;
            plane = normalized(plane);
        }
        *velocity = reject(*velocity, plane);
    }
    *velocity = reject(*velocity, down.normal);
    *position = new_position;
    /* Remaining time is proportional to remaining distance. */
    *remaining *= 1.0f - tracer.fraction;
    return true;
}

void mover_move(Mover *m, V3 movement, V3 steered, float dt, const PhysWorld *world)
{
    /* The box's center is half its height above the feet. */
    V3 position = add(m->feet, v3(0, 0, m->half.z));
    const float swim_level = m->swim_level + m->half.z;
    World w = { m->half, world, position };
    V3 velocity = movement;
    V3 inertia = m->inertia;
    /* On land, jumping off the ground (or a slope, if it beats sliding down
     * it) sets off what the jump carries; in the air, it's added to the
     * movement. */
    if (position.z < swim_level || m->flies)
        velocity = steered;
    else if ((velocity.z > 0.0f && m->on_ground && !m->on_slope) ||
             (velocity.z > 0.0f && velocity.z + inertia.z <= -velocity.z && m->on_slope))
        inertia = velocity;
    else if (!m->on_ground || m->on_slope)
        velocity = add(velocity, inertia);

    V3 orig_velocity = velocity;
    V3 new_position = position;
    float remaining = dt;
    int times_slid = 0;
    V3 last_slide = v3(0, 0, 1), last_slide_fallback = v3(0, 0, 1);
    bool force_ground_test = false;

    for (int i = 0; i < MAX_ITERATIONS && remaining > 0.0001f; i++) {
        V3 next = add(new_position, scale(velocity, remaining));
        const bool underwater = new_position.z < swim_level;
        /* If not able to fly, don't allow to swim up into the air. */
        if (!m->flies && next.z > swim_level && underwater) {
            velocity = reject(velocity, v3(0, 0, -1));
            continue;
        }
        if (!((double)length2(sub(new_position, next)) > 0.0001))
            break; /* nearly the same: don't creep into anything */
        Trace tracer;
        trace(&w, new_position, next, m->on_ground, &tracer);
        if (tracer.fraction >= 1.0f) {
            new_position = tracer.end;
            break;
        }

        bool seen_ground = !m->flies && !underwater &&
                           ((m->on_ground && !m->on_slope) || mover_walkable(tracer.normal));

        /* We hit something. Check if we can step up (not onto actors). */
        float hit_height = tracer.point.z - tracer.end.z + m->half.z;
        const V3 old_position = new_position;
        bool used_step = false;
        if (!tracer.actor && hit_height < MOVER_STEP_UP)
            used_step = step(&w, &new_position, &velocity, &remaining, seen_ground, i == 0);
        if (used_step) {
            if (m->only_swims && new_position.z + m->half.z > m->water)
                new_position = old_position;
            else if (!m->flies && position.z >= swim_level)
                force_ground_test = true;
            continue;
        }

        /* Can't step up, so slide against what we ran into. */
        remaining *= 1.0f - tracer.fraction;
        V3 plane = tracer.normal;
        V3 orig_plane = plane;
        /* If we touched the ground this frame, and what we ran into is a wall
         * of some sort, pretend its normal points horizontally (no snagging
         * on slightly downward-facing walls, no crawling up the bases of
         * very steep ones). */
        if (seen_ground && !mover_walkable(plane) && plane.z != 0.0f) {
            plane.z = 0.0f;
            plane = normalized(plane);
        }
        /* Move up to what we ran into, with a bit of a margin. */
        if (length2(sub(new_position, tracer.end)) > COLLISION_MARGIN * COLLISION_MARGIN) {
            V3 direction = normalized(velocity);
            new_position = sub(tracer.end, scale(direction, COLLISION_MARGIN));
        }
        V3 new_velocity = dot(velocity, plane) <= 0.0f ? reject(velocity, plane) : velocity;
        bool used_seam = false;

        /* Slide along the seam when this plane and the last form an acute
         * angle (with the planes' own normals, or some geometry snags). */
        if (times_slid > 0) {
            float dot_a = dot(last_slide, orig_plane);
            float dot_b = times_slid <= 1 ? 1.0f : dot(last_slide_fallback, orig_plane);
            if (dot_a <= 0.0f || dot_b <= 0.0f) {
                V3 best = last_slide;
                if (dot_b < dot_a) {
                    best = last_slide_fallback;
                    last_slide = last_slide_fallback;
                }
                V3 constraint = cross(best, orig_plane);
                if (length2(constraint) > 0.0f) {
                    constraint = normalized(constraint);
                    new_velocity = project(velocity, constraint);
                    V3 average = normalized(add(best, orig_plane));
                    Trace t;
                    trace(&w, new_position,
                          add(new_position, scale(average, COLLISION_MARGIN * 2.0f)), false, &t);
                    new_position = scale(add(new_position, t.end), 0.5f);
                    used_seam = true;
                }
            }
        }
        /* Move away from the plane slightly, if possible: less getting
         * stuck in concave geometry (the gaps above Ald'ruhn's railings). */
        if (!used_seam) {
            Trace t;
            trace(&w, new_position, add(new_position, scale(plane, COLLISION_MARGIN * 2.0f)), false,
                  &t);
            new_position = scale(add(new_position, t.end), 0.5f);
        }
        /* Stop if this sent us mostly back along the ground. */
        if (seen_ground && dot(new_velocity, orig_velocity) <= 0.0f) {
            V3 perpendicular = cross(new_velocity, orig_velocity);
            if (length2(perpendicular) > 0.0f && fabsf(normalized(perpendicular).z) > 0.7071f)
                break;
        }
        /* No sliding up steep slopes with gravity on. */
        if (new_position.z >= swim_level && !m->flies && !mover_walkable(plane) && !used_seam)
            new_velocity.z = fpu_min(new_velocity.z, velocity.z);

        times_slid++;
        last_slide_fallback = last_slide;
        last_slide = orig_plane;
        velocity = new_velocity;
    }

    bool on_ground = false, on_slope = false;
    if (force_ground_test || (inertia.z <= 0.0f && new_position.z >= swim_level)) {
        float drop = 2.0f * GROUND_OFFSET + (m->on_ground ? MOVER_STEP_DOWN : 0.0f);
        Trace t;
        trace(&w, new_position, add(new_position, v3(0, 0, -drop)), m->on_ground, &t);
        if (t.fraction < 1.0f && t.actor) {
            /* Vanilla allows actors to float on top of other actors. Do
             * not push them off. */
            if (!m->flies && mover_walkable(t.normal) && t.end.z + GROUND_OFFSET <= new_position.z)
                new_position.z = t.end.z + GROUND_OFFSET;
        } else if (t.fraction < 1.0f) {
            on_ground = true;
            on_slope = !mover_walkable(t.normal);
            if (!m->flies && !on_slope) {
                if (t.fraction * drop > GROUND_OFFSET) {
                    new_position.z = t.end.z + GROUND_OFFSET;
                } else {
                    new_position.z = t.end.z;
                    Trace up;
                    trace(&w, new_position, add(new_position, v3(0, 0, 2.0f * GROUND_OFFSET)),
                          false, &up);
                    new_position = scale(add(new_position, up.end), 0.5f);
                }
            }
        }
        /* Stuck actors count as on flat ground: buggy collisions when
         * inside of things can break ground detection. */
        if (m->stuck_frames > 0) {
            on_ground = true;
            on_slope = false;
        }
    }
    if ((on_ground && !on_slope) || new_position.z < swim_level || m->flies) {
        m->inertia = v3(0, 0, 0);
    } else {
        inertia.z = fpu_max(inertia.z - dt * MOVER_GRAVITY, MOVER_MAX_FALL);
        m->inertia = inertia;
    }
    m->on_ground = on_ground;
    m->on_slope = on_slope;
    m->feet = sub(new_position, v3(0, 0, m->half.z));
}

bool mover_trace_down_box(V3 half, V3 offset, V3 position, float max_height, const PhysWorld *world,
                          const PhysTri *ray_tris, int ray_count, V3 *out, bool *on_slope)
{
    PhysWorld still = { world->tris, NULL, 0 };
    World w = { half, &still, { 0, 0, 0 } };
    V3 from = add(position, offset);
    Trace t;
    trace(&w, from, add(from, v3(0, 0, -max_height)), false, &t);
    if (t.fraction >= 1.0f)
        return false;
    /* Check we actually found a valid spawn point, with an infinitely thin
     * ray this time (some broken door destinations in Morrowind.esm need
     * it, where the box would overlap other geometry). */
    V3 landed = sub(t.end, offset);
    V3 near = sub(position, world->tris.origin);
    float ray = 0.0f;
    V3 ray_normal = v3(0, 0, 1);
    bool ray_hit = false;
    for (int i = 0; i < ray_count; i++) {
        PhysTri rel = { { sub(ray_tris[i].v[0], near), sub(ray_tris[i].v[1], near),
                          sub(ray_tris[i].v[2], near) } };
        float d;
        if (ray_hits_triangle(v3(0, 0, -1), &rel, &d) && d <= max_height && (!ray_hit || d < ray)) {
            ray = d;
            ray_hit = true;
            ray_normal = normalized(cross(sub(rel.v[1], rel.v[0]), sub(rel.v[2], rel.v[0])));
            if (ray_normal.z < 0.0f) /* Bullet's faces the ray's start */
                ray_normal = scale(ray_normal, -1.0f);
        }
    }
    V3 ray_point = sub(position, v3(0, 0, ray));
    if (ray_hit && (length2(sub(ray_point, landed)) > 35.0f * 35.0f || !mover_walkable(t.normal))) {
        *on_slope = !mover_walkable(ray_normal);
        *out = add(ray_point, v3(0, 0, GROUND_OFFSET));
        return true;
    }
    *on_slope = !mover_walkable(t.normal);
    *out = add(landed, v3(0, 0, GROUND_OFFSET));
    return true;
}

bool mover_trace_down(Mover *m, float max_height, const PhysWorld *world, const PhysTri *ray_tris,
                      int ray_count)
{
    V3 feet;
    bool on_slope;
    if (!mover_trace_down_box(m->half, v3(0, 0, m->half.z), m->feet, max_height, world, ray_tris,
                              ray_count, &feet, &on_slope)) {
        m->on_ground = false;
        return false;
    }
    m->on_ground = true;
    m->inertia = v3(0, 0, 0);
    m->on_slope = on_slope;
    m->feet = feet;
    return true;
}

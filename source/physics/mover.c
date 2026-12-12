/* A port of OpenMW's MovementSolver::move and Stepper::step
 * (apps/openmw/mwphysics/movementsolver.cpp, stepper.cpp), for the player
 * on land: what OpenMW does for water, flying, actors and storms is left
 * out. The comments are OpenMW's where they explain a step. */
#include <math.h>
#include <stdbool.h>

#include "physics/mover.h"

#define COS_MAX_SLOPE    0.6946584f /* cos(46 degrees) */
#define COLLISION_MARGIN 0.2f       /* sCollisionMargin */
#define GROUND_OFFSET    1.0f       /* sGroundOffset */
#define MIN_STEP         10.0f      /* sMinStep: tiny unwalkable slopes */
#define MIN_STEP2        20.0f      /* sMinStep2: shorter but wider ones */
#define MAX_ITERATIONS   8          /* sMaxIterations */

typedef struct World {
    V3 half;
    const PhysTri *tris;
    int count;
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
    float l = sqrtf(dot(a, a));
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

static void trace(const World *w, V3 from, V3 to, Trace *t)
{
    sweep_box(w->half, from, to, w->tris, w->count, t);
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
}

/* Can't step down onto air or non-walkable slopes (or actors). */
static bool can_step_down(const Trace *t)
{
    return t->hit && t->normal.z > COS_MAX_SLOPE;
}

/* Stairstepping algorithms work by moving up to avoid the step, moving
 * forwards, then moving back down onto the ground. */
static bool step(const World *w, V3 *position, V3 *velocity, float *remaining, bool on_ground,
                 bool first_iteration)
{
    if (velocity->x == 0.0f && velocity->y == 0.0f)
        return false;

    Trace up;
    trace(w, *position, add(*position, v3(0, 0, MOVER_STEP_UP)), &up);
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
    float move_distance = sqrtf(length2(normal_move));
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

        trace(w, tracer_pos, dest, &tracer);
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
            trace(w, dest, away, &temp);
            if (temp.fraction > 0.5f)
                dest = add(dest,
                           scale(tracer.normal, COLLISION_MARGIN * (temp.fraction * 2.0f - 1.0f)));
        }

        /* Don't step down below the original height on attempt 3. */
        down_step = attempt > 2 ? up_distance : move_distance + up_distance + MOVER_STEP_DOWN;
        trace(w, dest, add(dest, v3(0, 0, -down_step)), &down);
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

void mover_step(Mover *m, float vx, float vy, float dt, const PhysTri *tris, int count)
{
    mover_move(m, v3(vx, vy, 0.0f), dt, tris, count);
}

void mover_move(Mover *m, V3 movement, float dt, const PhysTri *tris, int count)
{
    World w = { m->half, tris, count };
    /* The box's center is half its height above the feet. */
    V3 position = add(m->feet, v3(0, 0, m->half.z));
    V3 velocity = movement;
    V3 inertia = m->inertia;
    /* Jumping off the ground (or a slope, if it beats sliding down it) sets
     * off what the jump carries; in the air, it's added to the movement. */
    if ((velocity.z > 0.0f && m->on_ground && !m->on_slope) ||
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
        if (length2(sub(new_position, next)) <= 0.0001f)
            break; /* nearly the same: don't creep into anything */
        Trace tracer;
        trace(&w, new_position, next, &tracer);
        if (!tracer.hit) {
            new_position = tracer.end;
            break;
        }

        bool seen_ground = (m->on_ground && !m->on_slope) || mover_walkable(tracer.normal);

        /* We hit something. Check if we can step up. */
        float hit_height = tracer.point.z - tracer.end.z + m->half.z;
        bool used_step = false;
        if (hit_height < MOVER_STEP_UP)
            used_step = step(&w, &new_position, &velocity, &remaining, seen_ground, i == 0);
        if (used_step) {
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
                          add(new_position, scale(average, COLLISION_MARGIN * 2.0f)), &t);
                    new_position = scale(add(new_position, t.end), 0.5f);
                    used_seam = true;
                }
            }
        }
        /* Move away from the plane slightly, if possible: less getting
         * stuck in concave geometry (the gaps above Ald'ruhn's railings). */
        if (!used_seam) {
            Trace t;
            trace(&w, new_position, add(new_position, scale(plane, COLLISION_MARGIN * 2.0f)), &t);
            new_position = scale(add(new_position, t.end), 0.5f);
        }
        /* Stop if this sent us mostly back along the ground. */
        if (seen_ground && dot(new_velocity, orig_velocity) <= 0.0f) {
            V3 perpendicular = cross(new_velocity, orig_velocity);
            if (length2(perpendicular) > 0.0f && fabsf(normalized(perpendicular).z) > 0.7071f)
                break;
        }
        /* No sliding up steep slopes with gravity on. */
        if (!mover_walkable(plane) && !used_seam)
            new_velocity.z = fminf(new_velocity.z, velocity.z);

        times_slid++;
        last_slide_fallback = last_slide;
        last_slide = orig_plane;
        velocity = new_velocity;
    }

    bool on_ground = false, on_slope = false;
    if (force_ground_test || inertia.z <= 0.0f) {
        float drop = 2.0f * GROUND_OFFSET + (m->on_ground ? MOVER_STEP_DOWN : 0.0f);
        Trace t;
        trace(&w, new_position, add(new_position, v3(0, 0, -drop)), &t);
        if (t.hit) {
            on_ground = true;
            on_slope = !mover_walkable(t.normal);
            if (!on_slope) {
                if (t.fraction * drop > GROUND_OFFSET) {
                    new_position.z = t.end.z + GROUND_OFFSET;
                } else {
                    new_position.z = t.end.z;
                    Trace up;
                    trace(&w, new_position, add(new_position, v3(0, 0, 2.0f * GROUND_OFFSET)), &up);
                    new_position = scale(add(new_position, up.end), 0.5f);
                }
            }
        }
    }
    if (on_ground && !on_slope) {
        m->inertia = v3(0, 0, 0);
    } else {
        inertia.z = fmaxf(inertia.z - dt * MOVER_GRAVITY, MOVER_MAX_FALL);
        m->inertia = inertia;
    }
    m->on_ground = on_ground;
    m->on_slope = on_slope;
    m->feet = sub(new_position, v3(0, 0, m->half.z));
}

bool mover_trace_down(Mover *m, float max_height, const PhysTri *tris, int count)
{
    World w = { m->half, tris, count };
    V3 position = add(m->feet, v3(0, 0, m->half.z));
    Trace t;
    trace(&w, position, add(position, v3(0, 0, -max_height)), &t);
    if (!t.hit) {
        m->on_ground = false;
        return false;
    }
    m->feet = sub(add(t.end, v3(0, 0, GROUND_OFFSET)), v3(0, 0, m->half.z));
    m->on_ground = true;
    m->on_slope = !mover_walkable(t.normal);
    m->inertia = v3(0, 0, 0);
    return true;
}

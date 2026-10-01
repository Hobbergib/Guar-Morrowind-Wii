#include <math.h>
#include <string.h>

#include "input/swing.h"

/*
 * Wii Remote accelerometer axes (wiiuse gforce), remote held pointing at the
 * screen with the buttons up: +Y runs along the remote toward the IR camera,
 * +Z comes out of the button face, X runs across it. At rest the sensor
 * reads about 1 g pointing up, which is how gravity is estimated.
 *
 * Tuning values are in g and in frames (60 per second). They are first
 * guesses: tune them on hardware and in Dolphin (emulated "Swing" input).
 */
#define START_G 1.3f /* dynamic acceleration that starts a swing */
#define FULL_G  3.0f /* dynamic acceleration that counts as full strength */
/* A thrust is a straight push without the wrist whip that makes slashes and
 * chops spike, so a forward push starts a swing at a lower level. Tuned on
 * hardware: thrusts needed a forceful push with only START_G. */
#define THRUST_START_G 0.9f /* forward acceleration that starts a swing */
#define THRUST_FULL_G  2.0f /* forward push that counts as full strength */
#define TRACK_FRAMES   4    /* frames of motion used to pick the direction */
#define WINDUP_FRAMES  30   /* how long a pull-back waits for its thrust */
/* Stopping a pull-back takes a forward push as strong as the pull-back
 * itself, which looked like a thrust on hardware. A thrust only counts once
 * the remote moves forward again, at this fraction of the pull-back's
 * speed. */
#define WINDUP_MARGIN   0.4f
#define CALM_G          0.5f  /* below this the remote counts as settled */
#define QUIET_FRAMES    6     /* settled frames needed to end the cooldown */
#define MIN_COOLDOWN    12    /* never accept a new swing sooner than this */
#define MAX_COOLDOWN    60    /* give up waiting for the remote to settle */
#define GRAVITY_ALPHA   0.08f /* low-pass rate for the gravity estimate */
#define STILL_TOLERANCE 0.12f /* |reading| within 1 g +- this means "not moving" */

/* Which way +X points is unconfirmed; flip this if left and right slashes
 * come out reversed on hardware. Only affects SwingEvent.side. */
#define SIDE_SIGN 1

static float dot3(const float a[3], const float b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static float len3(const float a[3])
{
    return sqrtf(dot3(a, a));
}

static void cross3(const float a[3], const float b[3], float out[3])
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

/* Removes the part of v along unit vector 'up' and normalizes what is left.
 * Returns the length before normalizing. */
static float horizontal(const float v[3], const float up[3], float out[3])
{
    float d = dot3(v, up);
    for (int i = 0; i < 3; i++)
        out[i] = v[i] - d * up[i];
    float len = len3(out);
    if (len > 1e-6f) {
        for (int i = 0; i < 3; i++)
            out[i] /= len;
    }
    return len;
}

void swing_init(SwingDetector *s)
{
    memset(s, 0, sizeof(*s));
    s->state = SWING_IDLE;
}

static void update_gravity(SwingDetector *s, const float a[3])
{
    float mag = len3(a);

    if (!s->have_gravity) {
        /* Assume "buttons up" until the first calm reading arrives. */
        if (fabsf(mag - 1.0f) < STILL_TOLERANCE) {
            s->grav[0] = a[0];
            s->grav[1] = a[1];
            s->grav[2] = a[2];
        } else {
            s->grav[0] = 0.0f;
            s->grav[1] = 0.0f;
            s->grav[2] = 1.0f;
        }
        s->have_gravity = true;
        return;
    }

    /* Only learn from readings that look like the remote is held still, so a
     * swing doesn't drag the estimate. */
    if (fabsf(mag - 1.0f) < STILL_TOLERANCE) {
        for (int i = 0; i < 3; i++)
            s->grav[i] += (a[i] - s->grav[i]) * GRAVITY_ALPHA;
    }
}

/* Directions in the room, expressed in remote space: up (from gravity),
 * forward (the way the remote points, flattened onto the floor), and
 * sideways. When the remote points nearly straight up or down, its
 * pointing direction has no horizontal part; then the face of the remote
 * gives the forward direction (-Z when tipped up, +Z when tipped down). */
static void room_axes(const SwingDetector *s, float up[3], float fwd[3], float side[3])
{
    float glen = len3(s->grav);
    for (int i = 0; i < 3; i++)
        up[i] = s->grav[i] / glen;

    static const float k_axis_y[3] = { 0.0f, 1.0f, 0.0f };
    if (horizontal(k_axis_y, up, fwd) < 0.3f) {
        float face[3] = { 0.0f, 0.0f, dot3(k_axis_y, up) > 0.0f ? -1.0f : 1.0f };
        horizontal(face, up, fwd);
    }
    cross3(fwd, up, side);
}

static float clamp01(float v)
{
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

/* The tracked push's average acceleration, split into room directions. */
static void push_components(const SwingDetector *s, float *vertical, float *forward, float *side)
{
    float up[3], fwd[3], side_axis[3];
    room_axes(s, up, fwd, side_axis);
    float n = s->samples > 0 ? (float)s->samples : 1.0f;
    *vertical = dot3(s->sum, up) / n;
    *forward = dot3(s->sum, fwd) / n;
    *side = dot3(s->sum, side_axis) / n;
}

/* Pulling the remote back toward yourself is how people wind up a strong
 * thrust. It isn't an attack itself: the thrust comes right after it. */
static bool is_windup(const SwingDetector *s)
{
    float vertical, forward, side;
    push_components(s, &vertical, &forward, &side);
    return forward < 0.0f && -forward > fabsf(vertical) && -forward > fabsf(side);
}

static void classify(const SwingDetector *s, SwingEvent *out)
{
    float vertical, forward, side;
    push_components(s, &vertical, &forward, &side);
    out->swung = true;
    out->up = vertical;
    out->forward = forward;
    out->sideways = side * SIDE_SIGN;

    /* A swinging arc pulls the remote back toward the wrist (centripetal
     * acceleration), so only a clearly forward push counts as a thrust. */
    if (forward > 0.0f && forward > fabsf(vertical) && forward > fabsf(side)) {
        out->type = ATTACK_THRUST;
        out->side = 0;
        out->strength = clamp01((forward - THRUST_START_G) / (THRUST_FULL_G - THRUST_START_G));
        return;
    }
    if (fabsf(vertical) >= fabsf(side)) {
        out->type = ATTACK_CHOP;
        out->side = 0;
    } else {
        out->type = ATTACK_SLASH;
        out->side = (side > 0.0f ? 1 : -1) * SIDE_SIGN;
    }
    out->strength = clamp01((s->peak - START_G) / (FULL_G - START_G));
}

/* A pull-back is tracked from the same level as a thrust, so it can be
 * recognized as a wind-up. Otherwise stopping a gentle pull-back looks like a
 * weak thrust, and the cooldown after it swallows the real thrust. */
static bool starts_swing(const SwingDetector *s, float dyn_mag)
{
    return dyn_mag >= START_G || fabsf(s->motion[1]) >= THRUST_START_G;
}

static void start_tracking(SwingDetector *s, const float dyn[3], float dyn_mag)
{
    s->state = SWING_TRACKING;
    s->frames = 1;
    s->samples = 1;
    s->peak = dyn_mag;
    for (int i = 0; i < 3; i++)
        s->sum[i] = dyn[i];
}

/* During a wind-up, a mostly forward push may only be the pull-back
 * stopping. It can start a swing once the remote is moving forward again;
 * a push in another direction (a chop or slash) can start one right away. */
static bool windup_allows_start(const SwingDetector *s)
{
    float fwd = s->motion[1];
    bool mostly_forward = fwd > fabsf(s->motion[0]) && fwd > fabsf(s->motion[2]);
    return !mostly_forward || s->speed > WINDUP_MARGIN * s->pullback;
}

/* Speed is counted from the first tracked frame and carries on through a
 * wind-up and the swing after it. Also keeps the fastest backward speed. */
static void add_speed(SwingDetector *s)
{
    s->speed += s->motion[1];
    if (-s->speed > s->pullback)
        s->pullback = -s->speed;
}

bool swing_update(SwingDetector *s, const float accel[3], SwingEvent *out)
{
    if (s->state == SWING_IDLE)
        update_gravity(s, accel);

    float dyn[3];
    for (int i = 0; i < 3; i++)
        dyn[i] = accel[i] - s->grav[i];
    float dyn_mag = len3(dyn);

    float up[3], fwd[3], side_axis[3];
    room_axes(s, up, fwd, side_axis);
    s->motion[0] = dot3(dyn, up);
    s->motion[1] = dot3(dyn, fwd);
    s->motion[2] = dot3(dyn, side_axis) * SIDE_SIGN;

    s->frames++;

    switch (s->state) {
    case SWING_IDLE:
        if (starts_swing(s, dyn_mag)) {
            s->speed = 0.0f;
            s->pullback = 0.0f;
            add_speed(s);
            start_tracking(s, dyn, dyn_mag);
        }
        return false;

    case SWING_TRACKING:
        add_speed(s);
        if (dyn_mag > s->peak)
            s->peak = dyn_mag;
        /* Only the push phase says where the swing is going. It ends when
         * the acceleration fades or turns against the push: the rest is
         * braking in the other direction. */
        bool braking = dot3(dyn, s->sum) < 0.0f;
        if (dyn_mag >= CALM_G && !braking) {
            for (int i = 0; i < 3; i++)
                s->sum[i] += dyn[i];
            s->samples++;
        }
        if (s->frames >= TRACK_FRAMES || dyn_mag < CALM_G || braking) {
            if (is_windup(s)) {
                /* The push that ends a pull-back can run straight into the
                 * thrust, so look at this frame again as a possible start. */
                s->state = SWING_WINDUP;
                s->frames = 0;
                if (starts_swing(s, dyn_mag) && windup_allows_start(s))
                    start_tracking(s, dyn, dyn_mag);
                return false;
            }
            classify(s, out);
            s->state = SWING_COOLDOWN;
            s->frames = 0;
            s->quiet_frames = 0;
            return true;
        }
        return false;

    case SWING_WINDUP:
        add_speed(s);
        if (starts_swing(s, dyn_mag) && windup_allows_start(s))
            start_tracking(s, dyn, dyn_mag);
        else if (s->frames >= WINDUP_FRAMES)
            s->state = SWING_IDLE; /* pulled back, but no thrust followed */
        return false;

    case SWING_COOLDOWN:
        s->quiet_frames = (dyn_mag < CALM_G) ? s->quiet_frames + 1 : 0;
        if ((s->frames >= MIN_COOLDOWN && s->quiet_frames >= QUIET_FRAMES) ||
            s->frames >= MAX_COOLDOWN) {
            s->state = SWING_IDLE;
            s->frames = 0;
        }
        return false;
    }

    return false;
}

bool swing_active(const SwingDetector *s)
{
    return s->state != SWING_IDLE;
}

AttackType attack_type_from_movement(float move_x, float move_y)
{
    const float moving = 0.25f;
    float ax = fabsf(move_x), ay = fabsf(move_y);

    if (ax < moving && ay < moving)
        return ATTACK_CHOP;
    return ay >= ax ? ATTACK_THRUST : ATTACK_SLASH;
}

const char *attack_type_name(AttackType type)
{
    switch (type) {
    case ATTACK_SLASH: return "slash";
    case ATTACK_CHOP: return "chop";
    case ATTACK_THRUST: return "thrust";
    default: return "none";
    }
}

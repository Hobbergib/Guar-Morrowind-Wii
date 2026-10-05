#include <math.h>
#include <string.h>

#include "input/swing.h"

/*
 * Wii Remote accelerometer axes (wiiuse gforce), remote held pointing at the
 * screen with the buttons up: +Y runs along the remote toward the IR camera,
 * +Z comes out of the button face, X runs across it. At rest the sensor
 * reads about 1 g pointing up, which is how gravity is estimated.
 *
 * Swings are read in the plane facing the screen: sideways is a slash, down
 * is a chop, up is a thrust. Pushes toward or away from the screen are
 * ignored. A forward thrust was tried first, but without MotionPlus a
 * pull-back, the push that stops it, and the forward part of a hard slash
 * all looked like thrusts on hardware.
 *
 * Tuning values are in g and milliseconds, and can be changed from the console
 * ("get swing"). Tune them on hardware and in Dolphin (emulated "Swing"
 * input).
 */
static SwingTuning s_tuning = {
    .start_g = 1.3f,
    .full_g = 3.0f,
    .track_ms = 60.0f,
    .calm_g = 0.5f,
    .quiet_ms = 90.0f,
    .min_cooldown = 190.0f,
    .max_cooldown = 990.0f,
    .pointer_hold = 160.0f,
};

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

SwingTuning *swing_tuning(void)
{
    return &s_tuning;
}

static float clamp01(float v)
{
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

/* Acceleration across the screen: up/down and sideways, not toward it. */
static float across(float up, float side)
{
    return sqrtf(up * up + side * side);
}

static void classify(const SwingDetector *s, SwingEvent *out)
{
    float n = s->samples > 0 ? (float)s->samples : 1.0f;
    float up = s->sum[0] / n;
    float side = s->sum[2] / n;

    out->swung = true;
    out->up = up;
    out->forward = s->sum[1] / n;
    out->sideways = side;
    float range = s_tuning.full_g - s_tuning.start_g;
    out->strength = range > 0.01f ? clamp01((s->peak - s_tuning.start_g) / range) : 1.0f;

    if (fabsf(up) >= fabsf(side)) {
        out->type = up > 0.0f ? ATTACK_THRUST : ATTACK_CHOP;
        out->side = 0;
    } else {
        out->type = ATTACK_SLASH;
        out->side = side > 0.0f ? 1 : -1;
    }
}

static void start_tracking(SwingDetector *s, float strength, float ms)
{
    s->state = SWING_TRACKING;
    s->ms = ms;
    s->samples = 1;
    s->peak = strength;
    for (int i = 0; i < 3; i++)
        s->sum[i] = s->motion[i];
}

bool swing_update(SwingDetector *s, const float accel[3], float dt, SwingEvent *out)
{
    if (s->state == SWING_IDLE)
        update_gravity(s, accel);

    float dyn[3];
    for (int i = 0; i < 3; i++)
        dyn[i] = accel[i] - s->grav[i];

    float up_axis[3], fwd_axis[3], side_axis[3];
    room_axes(s, up_axis, fwd_axis, side_axis);
    s->motion[0] = dot3(dyn, up_axis);
    s->motion[1] = dot3(dyn, fwd_axis);
    s->motion[2] = dot3(dyn, side_axis) * SIDE_SIGN;
    float strength = across(s->motion[0], s->motion[2]);

    float ms = dt * 1000.0f;
    s->ms += ms;

    switch (s->state) {
    case SWING_IDLE:
        if (strength >= s_tuning.start_g)
            start_tracking(s, strength, ms);
        return false;

    case SWING_TRACKING:
        if (strength > s->peak)
            s->peak = strength;
        /* Only the push phase says where the swing is going. It ends when
         * the acceleration fades or turns against the push: the rest is
         * braking in the other direction. */
        bool braking = s->motion[0] * s->sum[0] + s->motion[2] * s->sum[2] < 0.0f;
        if (strength >= s_tuning.calm_g && !braking) {
            for (int i = 0; i < 3; i++)
                s->sum[i] += s->motion[i];
            s->samples++;
        }
        if (s->ms >= s_tuning.track_ms || strength < s_tuning.calm_g || braking) {
            classify(s, out);
            s->state = SWING_COOLDOWN;
            s->ms = 0.0f;
            s->quiet_ms = 0.0f;
            return true;
        }
        return false;

    case SWING_COOLDOWN:
        s->quiet_ms = (len3(dyn) < s_tuning.calm_g) ? s->quiet_ms + ms : 0.0f;
        if ((s->ms >= s_tuning.min_cooldown && s->quiet_ms >= s_tuning.quiet_ms) ||
            s->ms >= s_tuning.max_cooldown) {
            s->state = SWING_IDLE;
            s->ms = 0.0f;
        }
        return false;
    }

    return false;
}

bool swing_holds_pointer(const SwingDetector *s)
{
    return s->state == SWING_TRACKING ||
           (s->state == SWING_COOLDOWN && s->ms < s_tuning.pointer_hold);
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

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
#define START_G        1.3f   /* dynamic acceleration that starts a swing */
#define FULL_G         3.0f   /* dynamic acceleration that counts as full strength */
#define TRACK_FRAMES   4      /* frames of motion used to pick the direction */
#define CALM_G         0.5f   /* below this the remote counts as settled */
#define QUIET_FRAMES   6      /* settled frames needed to end the cooldown */
#define MIN_COOLDOWN   12     /* never accept a new swing sooner than this */
#define MAX_COOLDOWN   60     /* give up waiting for the remote to settle */
#define GRAVITY_ALPHA  0.08f  /* low-pass rate for the gravity estimate */
#define STILL_TOLERANCE 0.12f /* |reading| within 1 g +- this means "not moving" */

/* Which way +X points is unconfirmed; flip this if left and right slashes
 * come out reversed on hardware. Only affects SwingEvent.side. */
#define SIDE_SIGN      1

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

static void classify(const SwingDetector *s, SwingEvent *out)
{
    float up[3];
    float glen = len3(s->grav);
    for (int i = 0; i < 3; i++)
        up[i] = s->grav[i] / glen;

    /* "Forward" is the remote's pointing direction flattened onto the floor.
     * When the remote points nearly straight up or down that projection
     * vanishes; then the face of the remote gives the forward direction
     * (-Z when tipped up, +Z when tipped down). */
    static const float k_axis_y[3] = { 0.0f, 1.0f, 0.0f };
    float fwd[3];
    if (horizontal(k_axis_y, up, fwd) < 0.3f) {
        float face[3] = { 0.0f, 0.0f, dot3(k_axis_y, up) > 0.0f ? -1.0f : 1.0f };
        horizontal(face, up, fwd);
    }

    float side_axis[3];
    cross3(fwd, up, side_axis);

    float vertical = dot3(s->sum, up);
    float forward = dot3(s->sum, fwd);
    float side = dot3(s->sum, side_axis);

    /* A swinging arc pulls the remote back toward the wrist (centripetal
     * acceleration), so only a clearly forward push counts as a thrust. */
    if (forward > 0.0f && forward > fabsf(vertical) && forward > fabsf(side)) {
        out->type = ATTACK_THRUST;
        out->side = 0;
    } else if (fabsf(vertical) >= fabsf(side)) {
        out->type = ATTACK_CHOP;
        out->side = 0;
    } else {
        out->type = ATTACK_SLASH;
        out->side = (side > 0.0f ? 1 : -1) * SIDE_SIGN;
    }

    float strength = (s->peak - START_G) / (FULL_G - START_G);
    out->strength = strength < 0.0f ? 0.0f : (strength > 1.0f ? 1.0f : strength);
}

bool swing_update(SwingDetector *s, const float accel[3], SwingEvent *out)
{
    if (s->state == SWING_IDLE)
        update_gravity(s, accel);

    float dyn[3];
    for (int i = 0; i < 3; i++)
        dyn[i] = accel[i] - s->grav[i];
    float dyn_mag = len3(dyn);

    s->frames++;

    switch (s->state) {
    case SWING_IDLE:
        if (dyn_mag >= START_G) {
            s->state = SWING_TRACKING;
            s->frames = 1;
            s->peak = dyn_mag;
            for (int i = 0; i < 3; i++)
                s->sum[i] = dyn[i];
        }
        return false;

    case SWING_TRACKING:
        if (dyn_mag > s->peak)
            s->peak = dyn_mag;
        /* Only the push phase says where the swing is going; once the
         * acceleration drops off, the rest is braking in the other direction. */
        if (dyn_mag >= CALM_G) {
            for (int i = 0; i < 3; i++)
                s->sum[i] += dyn[i];
        }
        if (s->frames >= TRACK_FRAMES || dyn_mag < CALM_G) {
            classify(s, out);
            s->state = SWING_COOLDOWN;
            s->frames = 0;
            s->quiet_frames = 0;
            return true;
        }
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
    case ATTACK_SLASH:  return "slash";
    case ATTACK_CHOP:   return "chop";
    case ATTACK_THRUST: return "thrust";
    default:            return "none";
    }
}

/*
 * swing.h - turns Wii Remote accelerometer readings into weapon swings.
 *
 * Morrowind has three melee attacks: slash (side to side), chop (overhead,
 * downward), and thrust (a stab). A physical swing is classified from the
 * direction the remote accelerates at the start of the motion, measured
 * relative to gravity so it works however the remote is tilted: sideways is
 * a slash, down is a chop, and up is a thrust. How hard the swing was becomes the attack's
 * strength, which stands in for Morrowind's hold-to-charge attack.
 *
 * This file is plain C with no libogc dependency, so it can be unit-tested
 * on a PC (see tests/host/).
 */
#ifndef GUAR_INPUT_SWING_H
#define GUAR_INPUT_SWING_H

#include <stdbool.h>

typedef enum AttackType {
    ATTACK_NONE = 0,
    ATTACK_SLASH,
    ATTACK_CHOP,
    ATTACK_THRUST,
} AttackType;

typedef struct SwingEvent {
    AttackType type;
    float strength; /* 0..1: 0 = barely over the threshold, 1 = full-force swing */
    int side;       /* slash only: -1 = toward the player's left, +1 = right, 0 = unknown */
    bool swung;     /* from a Wii Remote swing; false for a button attack */
    /* Average acceleration of the push, in g, relative to the room (swings
     * only): for tuning and diagnostics. */
    float up, forward, sideways;
} SwingEvent;

typedef enum SwingState {
    SWING_IDLE,     /* waiting for a swing to start */
    SWING_TRACKING, /* swing started; collecting its direction */
    SWING_COOLDOWN, /* swing reported; ignoring the follow-through */
} SwingState;

/* Tuning shared by every detector. input.c registers these as settings
 * ("swing.*"), so they can be changed from the console. Frames are display
 * frames: 60 per second (50 on PAL at 50 Hz). */
typedef struct SwingTuning {
    float start_g;    /* acceleration across the screen that starts a swing */
    float full_g;     /* acceleration that counts as full strength */
    int track_frames; /* frames of motion used to pick the direction */
    float calm_g;     /* below this the remote counts as settled */
    int quiet_frames; /* settled frames needed to end the cooldown */
    int min_cooldown; /* never accept a new swing sooner than this */
    int max_cooldown; /* give up waiting for the remote to settle */
    int pointer_hold; /* frames the pointer stays still after a swing is recognized */
} SwingTuning;

SwingTuning *swing_tuning(void);

typedef struct SwingDetector {
    SwingState state;
    int frames; /* frames spent in the current state */
    bool have_gravity;
    float grav[3];    /* running estimate of gravity in remote space (points up) */
    float sum[3];     /* motion (up, forward, sideways) summed while tracking */
    int samples;      /* frames added into sum */
    float peak;       /* largest acceleration across the screen while tracking, in g */
    int quiet_frames; /* consecutive calm frames during cooldown */
    float motion[3]; /* this frame's acceleration relative to the room: up, forward, sideways (g) */
} SwingDetector;

void swing_init(SwingDetector *s);

/*
 * Feed one accelerometer sample (in g, remote space, as wiiuse reports it in
 * WPADData.gforce), once per frame. Returns true when a swing is recognized,
 * filling *out.
 */
bool swing_update(SwingDetector *s, const float accel[3], SwingEvent *out);

/* True while the IR pointer should be held still: while a swing is being
 * tracked, and for a short time after it (SwingTuning.pointer_hold), because
 * the camera loses the sensor bar mid-swing. Shorter than the cooldown, so
 * waving the remote around doesn't freeze the cursor. */
bool swing_holds_pointer(const SwingDetector *s);

/* Morrowind's rule for button attacks: moving forward or back thrusts,
 * strafing slashes, standing still chops. Stick values are -1..1. */
AttackType attack_type_from_movement(float move_x, float move_y);

const char *attack_type_name(AttackType type);

#endif

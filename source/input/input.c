#include <math.h>

#include <gccore.h>
#include <wiiuse/wpad.h>

#include "core/settings.h"
#include "input/input.h"
#include "input/pointer.h"
#include "gfx/video.h"

#define GC_STICK_RANGE 80.0f /* typical usable range of PAD_StickX/Y */
#define CHARGE_SECONDS 1.0f  /* button attack: holding this long gives a full-strength swing */

/* Tunable from the console; registered in register_settings(). */
static float s_stick_deadzone = 0.20f;
static float s_look_box = 0.55f; /* pointer look: inner fraction of the screen that doesn't turn */

/*
 * Button bindings, one table per device. A binding fires when ALL of its bits
 * are held, so combos (like Start+Z) work. 0 means "not bound on this device".
 *
 * These are placeholders to get things running. Design the real layouts later.
 * Menu and gameplay actions may share a button (Attack and Tab Next on the
 * GameCube R trigger); each screen only reads the actions it cares about.
 */
/* clang-format off: the tables read best as aligned columns */
static const u32 k_gamecube_map[ACTION_COUNT] = {
    [ACTION_ACTIVATE] = PAD_BUTTON_A,
    [ACTION_BACK] = PAD_BUTTON_B,
    [ACTION_MENU] = PAD_BUTTON_START,
    [ACTION_JUMP] = PAD_BUTTON_X,
    [ACTION_TAB_PREV] = PAD_TRIGGER_L,
    [ACTION_TAB_NEXT] = PAD_TRIGGER_R,
    [ACTION_UI_UP] = PAD_BUTTON_UP,
    [ACTION_UI_DOWN] = PAD_BUTTON_DOWN,
    [ACTION_UI_LEFT] = PAD_BUTTON_LEFT,
    [ACTION_UI_RIGHT] = PAD_BUTTON_RIGHT,
    [ACTION_ATTACK] = PAD_TRIGGER_R,
    [ACTION_JOURNAL] = PAD_TRIGGER_L,
    [ACTION_QUESTS] = PAD_BUTTON_X,
    [ACTION_TOPICS] = PAD_BUTTON_Y,
    [ACTION_SHOW_ALL] = PAD_TRIGGER_Z,
    [ACTION_SYSTEM_EXIT] = PAD_BUTTON_START | PAD_TRIGGER_Z,
    [ACTION_DEBUG_OVERLAY] = PAD_TRIGGER_Z | PAD_BUTTON_DOWN,
};

static const u32 k_wiimote_map[ACTION_COUNT] = {
    [ACTION_ACTIVATE] = WPAD_BUTTON_A,       [ACTION_BACK] = WPAD_BUTTON_B,
    [ACTION_MENU] = WPAD_BUTTON_PLUS,        [ACTION_JUMP] = 0,
    [ACTION_TAB_PREV] = WPAD_BUTTON_1,       [ACTION_TAB_NEXT] = WPAD_BUTTON_2,
    [ACTION_UI_UP] = WPAD_BUTTON_UP,         [ACTION_UI_DOWN] = WPAD_BUTTON_DOWN,
    [ACTION_UI_LEFT] = WPAD_BUTTON_LEFT,     [ACTION_UI_RIGHT] = WPAD_BUTTON_RIGHT,
    [ACTION_ATTACK] = WPAD_BUTTON_B, /* for players who turn motion attacks off */
    [ACTION_JOURNAL] = WPAD_BUTTON_MINUS,    [ACTION_SHOW_ALL] = WPAD_BUTTON_MINUS,
    [ACTION_QUESTS] = WPAD_BUTTON_1,         [ACTION_TOPICS] = WPAD_BUTTON_2,
    [ACTION_SYSTEM_EXIT] = WPAD_BUTTON_HOME, [ACTION_DEBUG_OVERLAY] = WPAD_BUTTON_1 | WPAD_BUTTON_2,
};

static const u32 k_nunchuk_map[ACTION_COUNT] = {
    [ACTION_ACTIVATE] = WPAD_BUTTON_A,       [ACTION_BACK] = WPAD_BUTTON_B,
    [ACTION_MENU] = WPAD_BUTTON_PLUS,        [ACTION_JUMP] = WPAD_NUNCHUK_BUTTON_C,
    [ACTION_TAB_PREV] = WPAD_BUTTON_1,       [ACTION_TAB_NEXT] = WPAD_BUTTON_2,
    [ACTION_UI_UP] = WPAD_BUTTON_UP,         [ACTION_UI_DOWN] = WPAD_BUTTON_DOWN,
    [ACTION_UI_LEFT] = WPAD_BUTTON_LEFT,     [ACTION_UI_RIGHT] = WPAD_BUTTON_RIGHT,
    [ACTION_ATTACK] = WPAD_BUTTON_B, /* for players who turn motion attacks off */
    [ACTION_JOURNAL] = WPAD_BUTTON_MINUS,    [ACTION_SHOW_ALL] = WPAD_BUTTON_MINUS,
    [ACTION_QUESTS] = WPAD_BUTTON_1,         [ACTION_TOPICS] = WPAD_BUTTON_2,
    [ACTION_SYSTEM_EXIT] = WPAD_BUTTON_HOME, [ACTION_DEBUG_OVERLAY] = WPAD_BUTTON_1 | WPAD_BUTTON_2,
};

static const u32 k_classic_map[ACTION_COUNT] = {
    [ACTION_ACTIVATE] = WPAD_CLASSIC_BUTTON_A,
    [ACTION_BACK] = WPAD_CLASSIC_BUTTON_B,
    [ACTION_MENU] = WPAD_CLASSIC_BUTTON_PLUS,
    [ACTION_JUMP] = WPAD_CLASSIC_BUTTON_X,
    [ACTION_TAB_PREV] = WPAD_CLASSIC_BUTTON_ZL,
    [ACTION_TAB_NEXT] = WPAD_CLASSIC_BUTTON_ZR,
    [ACTION_UI_UP] = WPAD_CLASSIC_BUTTON_UP,
    [ACTION_UI_DOWN] = WPAD_CLASSIC_BUTTON_DOWN,
    [ACTION_UI_LEFT] = WPAD_CLASSIC_BUTTON_LEFT,
    [ACTION_UI_RIGHT] = WPAD_CLASSIC_BUTTON_RIGHT,
    [ACTION_ATTACK] = WPAD_CLASSIC_BUTTON_FULL_R,
    [ACTION_JOURNAL] = WPAD_CLASSIC_BUTTON_MINUS,
    [ACTION_QUESTS] = WPAD_CLASSIC_BUTTON_X,
    [ACTION_TOPICS] = WPAD_CLASSIC_BUTTON_Y,
    [ACTION_SHOW_ALL] = WPAD_CLASSIC_BUTTON_MINUS,
    [ACTION_SYSTEM_EXIT] = WPAD_CLASSIC_BUTTON_HOME,
    [ACTION_DEBUG_OVERLAY] = WPAD_CLASSIC_BUTTON_ZL | WPAD_CLASSIC_BUTTON_ZR,
};
/* clang-format on */

/* How long a newly connected Wii Remote gets to finish setting up its
 * Nunchuk or Classic Controller before the accelerometer and IR camera are
 * turned on (one second at 60 Hz). */
#define WIIMOTE_SETUP_FRAMES 60

static u32 s_actions_now;
static u32 s_actions_prev;
static InputDevice s_last_device = INPUT_DEVICE_NONE;
static u32 s_gamecube_ports; /* bit n set: a controller is in port n + 1 */
static int s_gamecube_port;  /* the port used most recently, 0-3 */
static InputDevice s_wiimote_kind = INPUT_DEVICE_NONE; /* what's on Wii Remote channel 1 */
static PointerState s_pointer;
static bool s_overridden;             /* this frame's input came from input_override() */
static bool s_consumed;               /* input_consume(): the rest of the frame sees none */
static InputDevice s_device_override; /* for scripted runs; NONE: off */
static int s_wiimote_frames;          /* frames since Wii Remote 1 connected */

/* Wii Remote reports counted over a one-second window. */
static int s_report_count, s_report_frames, s_reports_per_second;
static u32 s_controllers; /* input_controllers_state() */
static f32 s_move_x, s_move_y;
static f32 s_look_x, s_look_y;

/* Latest stick readings per device family, before choosing one. */
static f32 s_gc_x, s_gc_y, s_gc_cx, s_gc_cy;
static f32 s_wii_x, s_wii_y, s_wii_lx, s_wii_ly;

/* Attacks: Wii Remote swings, and button attacks charged by holding. */
static SwingDetector s_swing;
/* Off by default: the maintainer wants the Wii Remote for aiming, and
 * swing attacks maybe later as an option, with MotionPlus. */
static bool s_motion_attacks = false;
static f32 s_attack_hold; /* seconds the attack button has been held */
static bool s_attack_ready;
static SwingEvent s_attack_event;

static f32 apply_deadzone(f32 v)
{
    if (fabsf(v) < s_stick_deadzone)
        return 0.0f;
    /* Rescale so movement starts at 0 just outside the deadzone. */
    f32 sign = v < 0.0f ? -1.0f : 1.0f;
    f32 out = (fabsf(v) - s_stick_deadzone) / (1.0f - s_stick_deadzone);
    return sign * (out > 1.0f ? 1.0f : out);
}

static f32 clamp_range(f32 v, f32 lo, f32 hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static f32 clamp1(f32 v)
{
    return v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v);
}

static void joystick_to_xy(const joystick_t *js, f32 *x, f32 *y)
{
    /* wiiuse reports angle in degrees (0 = up, clockwise) and magnitude 0..1. */
    f32 mag = js->mag > 1.0f ? 1.0f : js->mag;
    f32 rad = js->ang * (f32)M_PI / 180.0f;
    *x = apply_deadzone(mag * sinf(rad));
    *y = apply_deadzone(mag * cosf(rad));
}

static u32 actions_from(const u32 map[ACTION_COUNT], u32 held)
{
    u32 bits = 0;
    for (int i = 0; i < ACTION_COUNT; i++) {
        if (map[i] != 0 && (held & map[i]) == map[i])
            bits |= 1u << i;
    }
    return bits;
}

static void register_settings(void)
{
    SwingTuning *swing = swing_tuning();
    settings_add_float("swing.start_g", &swing->start_g, 0.5f, 4.0f,
                       "acceleration (g) that starts a swing");
    settings_add_float("swing.full_g", &swing->full_g, 1.0f, 6.0f,
                       "acceleration (g) for a full-strength swing");
    settings_add_float("swing.track_ms", &swing->track_ms, 10.0f, 250.0f,
                       "ms of motion that pick the direction");
    settings_add_float("swing.calm_g", &swing->calm_g, 0.1f, 2.0f,
                       "below this (g) the remote counts as still");
    settings_add_float("swing.quiet_ms", &swing->quiet_ms, 0.0f, 1000.0f,
                       "ms the remote must stay still to end a swing");
    settings_add_float("swing.cooldown_min_ms", &swing->min_cooldown, 0.0f, 2000.0f,
                       "ms before another swing can start");
    settings_add_float("swing.cooldown_max_ms", &swing->max_cooldown, 10.0f, 4000.0f,
                       "longest wait (ms) for the remote to settle");
    settings_add_float("swing.pointer_hold_ms", &swing->pointer_hold, 0.0f, 1000.0f,
                       "ms the cursor stays still after a swing");

    PointerTuning *pointer = pointer_tuning();
    settings_add_float("pointer.smoothing", &pointer->smoothing, 0.05f, 1.0f,
                       "how fast the cursor follows (1 = no smoothing)");
    settings_add_float("pointer.deadzone", &pointer->deadzone, 0.0f, 10.0f,
                       "ignore aim jitter smaller than this (pixels)");
    settings_add_float("pointer.grace_ms", &pointer->grace, 0.0f, 2000.0f,
                       "ms to hold the cursor when tracking drops");

    settings_add_float("look.box", &s_look_box, 0.0f, 0.95f,
                       "middle part of the screen where pointing doesn't turn");
    settings_add_float("input.stick_deadzone", &s_stick_deadzone, 0.0f, 0.6f,
                       "ignore stick movement smaller than this");
    settings_add_bool("input.motion_attacks", &s_motion_attacks,
                      "Wii Remote swings attack (off, the default: B button only)");
}

void input_init(void)
{
    PAD_Init();
    WPAD_Init();
    /* The accelerometer and IR camera are turned on in update_wiimote_setup(),
     * once the remote has connected. */
    swing_init(&s_swing);
    pointer_init(&s_pointer);
    register_settings();
}

/* Width of the extra canvas on each side in widescreen (see draw2d.h). */
static f32 canvas_extra_x(void)
{
    return video_is_widescreen() ? (480.0f * 16.0f / 9.0f - 640.0f) * 0.5f : 0.0f;
}

/* Where the remote aims, in canvas coordinates, without libogc's clipping
 * to the screen. This repeats libogc's own conversion from IR camera space
 * (wiiuse/ir.c: ir_correct_for_bounds and ir_convert_to_vres) on the
 * smoothed position, which stays valid a little past the screen edges. */
static void ir_to_canvas(const struct ir_t *ir, f32 *x, f32 *y)
{
    const f32 xs = ir->aspect == WIIUSE_ASPECT_16_9 ? 660.0f : 560.0f; /* WM_ASPECT_*_X */
    const f32 ys = ir->aspect == WIIUSE_ASPECT_16_9 ? 370.0f : 420.0f; /* WM_ASPECT_*_Y */
    f32 sx = ir->sx - ir->offset[0] - (1024.0f - xs) * 0.5f;
    f32 sy = ir->sy - ir->offset[1] - (768.0f - ys) * 0.5f;
    f32 screen_x = sx / xs * (f32)ir->vres[0];
    f32 screen_y = sy / ys * (f32)ir->vres[1];

    /* IR is set up for 640x480; the canvas is wider than 640 in widescreen
     * (see draw2d.h). */
    f32 extra = canvas_extra_x();
    *x = -extra + screen_x * ((640.0f + 2.0f * extra) / 640.0f);
    *y = screen_y;
}

/* The pointer is held still after a swing only when swings attack. */
static bool swing_holds(const SwingDetector *s)
{
    return s_motion_attacks && swing_holds_pointer(s);
}

static void update_pointer(const WPADData *wd)
{
    /* Swinging the remote throws the IR camera around; with swing attacks
     * on, hold the cursor where it was until the swing settles. */
    if (swing_holds(&s_swing))
        return;

    bool tracking = wd && wd->ir.smooth_valid;
    f32 x = 0.0f, y = 0.0f;
    if (tracking)
        ir_to_canvas(&wd->ir, &x, &y);
    f32 extra = canvas_extra_x();
    pointer_update(&s_pointer, tracking, x, y, -extra, 640.0f + extra, 0.0f, 480.0f,
                   video_frame_seconds());
}

/* Pointer look: past the dead box in the middle of the screen, turn faster
 * the closer the cursor gets to the edge. */
static f32 edge_turn(f32 pos, f32 lo, f32 hi)
{
    f32 half = (hi - lo) * 0.5f;
    f32 n = clamp1((pos - (lo + half)) / half);
    if (fabsf(n) <= s_look_box)
        return 0.0f;
    f32 sign = n < 0.0f ? -1.0f : 1.0f;
    return sign * (fabsf(n) - s_look_box) / (1.0f - s_look_box);
}

static void update_look(void)
{
    s_look_x = s_look_y = 0.0f;

    switch (s_last_device) {
    case INPUT_DEVICE_GAMECUBE:
        s_look_x = s_gc_cx;
        s_look_y = s_gc_cy;
        break;
    case INPUT_DEVICE_CLASSIC:
        s_look_x = s_wii_lx;
        s_look_y = s_wii_ly;
        break;
    case INPUT_DEVICE_WIIMOTE:
    case INPUT_DEVICE_WIIMOTE_NUNCHUK:
        if (s_pointer.valid && !swing_holds(&s_swing)) {
            f32 extra = canvas_extra_x();
            s_look_x = edge_turn(s_pointer.x, -extra, 640.0f + extra);
            s_look_y = -edge_turn(s_pointer.y, 0.0f, 480.0f); /* screen y grows downward */
        }
        break;
    default: break;
    }
}

static void update_button_attack(void)
{
    if (input_held(ACTION_ATTACK)) {
        s_attack_hold += video_frame_seconds();
        return;
    }
    if (s_attack_hold > 0 && !s_attack_ready) {
        s_attack_event = (SwingEvent){ 0 };
        s_attack_event.type = attack_type_from_movement(s_move_x, s_move_y);
        s_attack_event.strength =
            s_attack_hold >= CHARGE_SECONDS ? 1.0f : s_attack_hold / CHARGE_SECONDS;
        s_attack_event.side = 0;
        s_attack_ready = true;
    }
    s_attack_hold = 0.0f;
}

/*
 * libogc turns on the data format the moment a Wii Remote connects, which is
 * also when it sets up a Nunchuk or Classic Controller. Doing both at once
 * can leave the attachment unrecognized (seen in Dolphin: the handshake
 * stops after its first step) or the pointer dead. So the remote starts with
 * buttons only, and the accelerometer and IR camera come on once the
 * attachment has had time to set up.
 */
static void update_wiimote_setup(bool connected)
{
    if (!connected) {
        if (s_wiimote_frames > 0) /* make the next connection start with buttons only */
            WPAD_SetDataFormat(WPAD_CHAN_0, WPAD_FMT_BTNS);
        s_wiimote_frames = 0;
        return;
    }
    if (++s_wiimote_frames == WIIMOTE_SETUP_FRAMES) {
        WPAD_SetDataFormat(WPAD_CHAN_0, WPAD_FMT_BTNS_ACC_IR);
        WPAD_SetVRes(WPAD_CHAN_0, 640, 480);
    }
}

/* Every real controller's buttons, and sticks in quarters of their way, in
 * one number: any one of them changing changes it. */
static u32 controllers_state(u32 wiimote_held)
{
    const f32 sticks[] = { s_gc_x, s_gc_y, s_gc_cx, s_gc_cy, s_wii_x, s_wii_y, s_wii_lx, s_wii_ly };
    u32 state = (u32)s_wiimote_kind * 31 + wiimote_held;
    for (int port = 0; port < 4; port++)
        state = state * 31 + ((s_gamecube_ports >> port) & 1u ? PAD_ButtonsHeld(port) : 0u);
    for (int i = 0; i < (int)(sizeof sticks / sizeof sticks[0]); i++)
        state = state * 31 + (u32)(s32)(sticks[i] * 4.0f);
    return state;
}

void input_update(void)
{
    s_attack_ready = false;

    s_actions_prev = s_actions_now;
    s_consumed = false;
    s_actions_now = 0;
    s_overridden = false;

    /* ---- GameCube controllers, ports 1-4 ----
     * Every port works, so the player can use any socket (handy when one is
     * broken). Buttons from all ports count; the sticks come from the port
     * that was used most recently. */
    s_gamecube_ports = PAD_ScanPads() & 0xF;
    s_gc_x = s_gc_y = s_gc_cx = s_gc_cy = 0.0f;
    for (int port = 0; port < 4; port++) {
        if (!(s_gamecube_ports & (1u << port)))
            continue;
        f32 x = clamp1(apply_deadzone(PAD_StickX(port) / GC_STICK_RANGE));
        f32 y = clamp1(apply_deadzone(PAD_StickY(port) / GC_STICK_RANGE));
        f32 cx = clamp1(apply_deadzone(PAD_SubStickX(port) / GC_STICK_RANGE));
        f32 cy = clamp1(apply_deadzone(PAD_SubStickY(port) / GC_STICK_RANGE));

        s_actions_now |= actions_from(k_gamecube_map, PAD_ButtonsHeld(port));
        if (PAD_ButtonsDown(port) != 0 || x != 0.0f || y != 0.0f || cx != 0.0f || cy != 0.0f) {
            s_gamecube_port = port;
            s_last_device = INPUT_DEVICE_GAMECUBE;
        }
        if (port == s_gamecube_port) {
            s_gc_x = x;
            s_gc_y = y;
            s_gc_cx = cx;
            s_gc_cy = cy;
        }
    }

    /* ---- Wii Remote, channel 1, plus whatever is plugged into it ---- */
    s_report_count += WPAD_ScanPads();
    if (++s_report_frames >= (int)(1.0f / video_frame_seconds() + 0.5f)) {
        s_reports_per_second = s_report_count;
        s_report_count = s_report_frames = 0;
    }
    u32 exp_type = WPAD_EXP_NONE, wiimote_held = 0;
    bool wii_connected = (WPAD_Probe(WPAD_CHAN_0, &exp_type) == WPAD_ERR_NONE);
    update_wiimote_setup(wii_connected);
    s_wiimote_kind = INPUT_DEVICE_NONE;

    if (wii_connected) {
        WPADData *wd = WPAD_Data(WPAD_CHAN_0);
        u32 held = WPAD_ButtonsHeld(WPAD_CHAN_0);
        u32 down = WPAD_ButtonsDown(WPAD_CHAN_0);
        wiimote_held = held;

        InputDevice kind;
        const u32 *map;
        s_wii_x = s_wii_y = s_wii_lx = s_wii_ly = 0.0f;

        if (exp_type == WPAD_EXP_CLASSIC) {
            kind = INPUT_DEVICE_CLASSIC;
            map = k_classic_map;
            joystick_to_xy(&wd->exp.classic.ljs, &s_wii_x, &s_wii_y);
            joystick_to_xy(&wd->exp.classic.rjs, &s_wii_lx, &s_wii_ly);
        } else if (exp_type == WPAD_EXP_NUNCHUK) {
            kind = INPUT_DEVICE_WIIMOTE_NUNCHUK;
            map = k_nunchuk_map;
            joystick_to_xy(&wd->exp.nunchuk.js, &s_wii_x, &s_wii_y);
        } else {
            kind = INPUT_DEVICE_WIIMOTE;
            map = k_wiimote_map;
        }

        s_wiimote_kind = kind;
        s_actions_now |= actions_from(map, held);

        /* Run the swing detector all the time so it keeps its sense of
         * gravity, but ignore swings while a Classic Controller is in use
         * (the remote is just hanging off the player's wrist). */
        const float accel[3] = { wd->gforce.x, wd->gforce.y, wd->gforce.z };
        bool have_accel = (wd->data_present & WPAD_DATA_ACCEL) != 0;
        if (!have_accel)
            swing_init(&s_swing); /* still setting up: see update_wiimote_setup() */
        SwingEvent swing;
        if (have_accel && swing_update(&s_swing, accel, video_frame_seconds(), &swing) &&
            kind != INPUT_DEVICE_CLASSIC) {
            s_last_device = kind;
            if (s_motion_attacks) {
                s_attack_event = swing;
                s_attack_ready = true;
            }
        }

        f32 old_x = s_pointer.x, old_y = s_pointer.y;
        bool was_valid = s_pointer.valid;
        update_pointer(wd);
        bool pointer_moved = s_pointer.valid && (!was_valid || fabsf(s_pointer.x - old_x) > 4.0f ||
                                                 fabsf(s_pointer.y - old_y) > 4.0f);

        if (down != 0 || s_wii_x != 0.0f || s_wii_y != 0.0f || pointer_moved)
            s_last_device = kind;
    } else {
        pointer_init(&s_pointer);
        s_wii_x = s_wii_y = s_wii_lx = s_wii_ly = 0.0f;
        swing_init(&s_swing);
    }

    /* Movement follows the device the player is actually using. */
    if (s_last_device == INPUT_DEVICE_GAMECUBE) {
        s_move_x = s_gc_x;
        s_move_y = s_gc_y;
    } else {
        s_move_x = s_wii_x;
        s_move_y = s_wii_y;
    }

    update_look();
    update_button_attack();
    s_controllers = controllers_state(wiimote_held);
}

void input_override(f32 move_x, f32 move_y, f32 look_x, f32 look_y, u32 actions)
{
    s_move_x = move_x;
    s_move_y = move_y;
    s_look_x = look_x;
    s_look_y = look_y;
    s_actions_now = actions;
    s_overridden = true; /* no pointer either: the script stands in for all of it */
}

void input_consume(void)
{
    s_consumed = true;
}

bool input_held(InputAction action)
{
    return !s_consumed && ((s_actions_now >> action) & 1u);
}

bool input_pressed(InputAction action)
{
    return !s_consumed && (((s_actions_now & ~s_actions_prev) >> action) & 1u);
}

f32 input_move_x(void)
{
    return s_consumed ? 0.0f : s_move_x;
}
f32 input_move_y(void)
{
    return s_consumed ? 0.0f : s_move_y;
}
f32 input_look_x(void)
{
    return s_consumed ? 0.0f : s_look_x;
}
f32 input_look_y(void)
{
    return s_consumed ? 0.0f : s_look_y;
}

bool input_attack(SwingEvent *out)
{
    if (s_consumed)
        return false;
    if (s_attack_ready && out)
        *out = s_attack_event;
    return s_attack_ready;
}

void input_motion(f32 out[3])
{
    for (int i = 0; i < 3; i++)
        out[i] = s_swing.motion[i];
}

f32 input_attack_charge(void)
{
    return s_attack_hold >= CHARGE_SECONDS ? 1.0f : s_attack_hold / CHARGE_SECONDS;
}

void input_set_motion_attacks(bool enabled)
{
    s_motion_attacks = enabled;
}

bool input_motion_attacks(void)
{
    return s_motion_attacks;
}

InputDevice input_last_device(void)
{
    return s_device_override != INPUT_DEVICE_NONE ? s_device_override : s_last_device;
}

void input_override_device(InputDevice device)
{
    s_device_override = device;
}

int input_wiimote_reports_per_second(void)
{
    return s_reports_per_second;
}

InputPointer input_pointer(void)
{
    /* Only show the cursor while a Wii Remote is the active device. Past the
     * screen edges it's shown at the edge. */
    InputPointer p = { 0 };
    if (s_overridden)
        return p;
    if (s_last_device != INPUT_DEVICE_WIIMOTE && s_last_device != INPUT_DEVICE_WIIMOTE_NUNCHUK)
        return p;
    f32 extra = canvas_extra_x();
    p.valid = s_pointer.valid;
    p.on_screen = s_pointer.on_screen;
    p.held = swing_holds(&s_swing);
    p.x = clamp_range(s_pointer.x, -extra, 640.0f + extra);
    p.y = clamp_range(s_pointer.y, 0.0f, 480.0f);
    return p;
}

u32 input_gamecube_ports(void)
{
    return s_gamecube_ports;
}

int input_gamecube_port(void)
{
    return s_gamecube_port;
}

InputDevice input_wiimote_kind(void)
{
    return s_wiimote_kind;
}

u32 input_controllers_state(void)
{
    return s_controllers;
}

const char *input_action_name(InputAction action)
{
    static const char *const k_names[ACTION_COUNT] = {
        [ACTION_ACTIVATE] = "Activate",
        [ACTION_BACK] = "Back",
        [ACTION_MENU] = "Menu",
        [ACTION_JUMP] = "Jump",
        [ACTION_TAB_PREV] = "TabPrev",
        [ACTION_TAB_NEXT] = "TabNext",
        [ACTION_UI_UP] = "Up",
        [ACTION_UI_DOWN] = "Down",
        [ACTION_UI_LEFT] = "Left",
        [ACTION_UI_RIGHT] = "Right",
        [ACTION_ATTACK] = "Attack",
        [ACTION_JOURNAL] = "Journal",
        [ACTION_QUESTS] = "Quests",
        [ACTION_TOPICS] = "Topics",
        [ACTION_SHOW_ALL] = "ShowAll",
        [ACTION_SYSTEM_EXIT] = "Exit",
        [ACTION_DEBUG_OVERLAY] = "Overlay",
    };
    return (action >= 0 && action < ACTION_COUNT) ? k_names[action] : "?";
}

const char *input_device_name(InputDevice device)
{
    switch (device) {
    case INPUT_DEVICE_GAMECUBE: return "GameCube Controller";
    case INPUT_DEVICE_WIIMOTE: return "Wii Remote";
    case INPUT_DEVICE_WIIMOTE_NUNCHUK: return "Wii Remote + Nunchuk";
    case INPUT_DEVICE_CLASSIC: return "Classic Controller";
    default: return "None";
    }
}

const char *input_button_name(InputDevice device, InputAction action)
{
    /* clang-format off */
    static const char *const k_gamecube[ACTION_COUNT] = {
        [ACTION_ACTIVATE] = "A", [ACTION_BACK] = "B", [ACTION_MENU] = "Start",
        [ACTION_JUMP] = "X", [ACTION_TAB_PREV] = "L", [ACTION_TAB_NEXT] = "R",
        [ACTION_UI_UP] = "Up", [ACTION_UI_DOWN] = "Down", [ACTION_UI_LEFT] = "Left",
        [ACTION_UI_RIGHT] = "Right", [ACTION_ATTACK] = "R", [ACTION_SYSTEM_EXIT] = "Start+Z",
        [ACTION_DEBUG_OVERLAY] = "Z+Down", [ACTION_JOURNAL] = "L", [ACTION_QUESTS] = "X",
        [ACTION_TOPICS] = "Y", [ACTION_SHOW_ALL] = "Z",
    };
    static const char *const k_wiimote[ACTION_COUNT] = {
        [ACTION_ACTIVATE] = "A", [ACTION_BACK] = "B", [ACTION_MENU] = "+",
        [ACTION_JUMP] = "", [ACTION_TAB_PREV] = "1", [ACTION_TAB_NEXT] = "2",
        [ACTION_UI_UP] = "Up", [ACTION_UI_DOWN] = "Down", [ACTION_UI_LEFT] = "Left",
        [ACTION_UI_RIGHT] = "Right", [ACTION_ATTACK] = "B", [ACTION_SYSTEM_EXIT] = "HOME",
        [ACTION_DEBUG_OVERLAY] = "1+2", [ACTION_JOURNAL] = "-", [ACTION_QUESTS] = "1",
        [ACTION_TOPICS] = "2", [ACTION_SHOW_ALL] = "-",
    };
    static const char *const k_classic[ACTION_COUNT] = {
        [ACTION_ACTIVATE] = "a", [ACTION_BACK] = "b", [ACTION_MENU] = "+",
        [ACTION_JUMP] = "x", [ACTION_TAB_PREV] = "ZL", [ACTION_TAB_NEXT] = "ZR",
        [ACTION_UI_UP] = "Up", [ACTION_UI_DOWN] = "Down", [ACTION_UI_LEFT] = "Left",
        [ACTION_UI_RIGHT] = "Right", [ACTION_ATTACK] = "R", [ACTION_SYSTEM_EXIT] = "HOME",
        [ACTION_DEBUG_OVERLAY] = "ZL+ZR", [ACTION_JOURNAL] = "-", [ACTION_QUESTS] = "x",
        [ACTION_TOPICS] = "y", [ACTION_SHOW_ALL] = "-",
    };
    /* clang-format on */
    if (action < 0 || action >= ACTION_COUNT)
        return "";
    const char *name;
    switch (device) {
    case INPUT_DEVICE_WIIMOTE: name = k_wiimote[action]; break;
    case INPUT_DEVICE_WIIMOTE_NUNCHUK:
        name = action == ACTION_JUMP ? "C" : k_wiimote[action];
        break;
    case INPUT_DEVICE_CLASSIC: name = k_classic[action]; break;
    default: name = k_gamecube[action]; break;
    }
    return name ? name : "";
}

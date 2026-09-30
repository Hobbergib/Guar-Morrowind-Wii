#include <math.h>

#include <gccore.h>
#include <wiiuse/wpad.h>

#include "input/input.h"
#include "gfx/video.h"

#define STICK_DEADZONE    0.20f
#define GC_STICK_RANGE    80.0f /* typical usable range of PAD_StickX/Y */
#define POINTER_SMOOTHING 0.35f /* 0..1, higher = snappier, noisier */
#define POINTER_DEADZONE  1.5f  /* pixels; ignore jitter below this */
#define LOOK_BOX          0.55f /* pointer look: inner fraction of the screen that doesn't turn */
#define CHARGE_FRAMES     60    /* button attack: frames of holding for a full-strength swing */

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
    [ACTION_ACTIVATE] = PAD_BUTTON_A,   [ACTION_BACK] = PAD_BUTTON_B,
    [ACTION_MENU] = PAD_BUTTON_START,   [ACTION_JUMP] = PAD_BUTTON_Y,
    [ACTION_TAB_PREV] = PAD_TRIGGER_L,  [ACTION_TAB_NEXT] = PAD_TRIGGER_R,
    [ACTION_UI_UP] = PAD_BUTTON_UP,     [ACTION_UI_DOWN] = PAD_BUTTON_DOWN,
    [ACTION_UI_LEFT] = PAD_BUTTON_LEFT, [ACTION_UI_RIGHT] = PAD_BUTTON_RIGHT,
    [ACTION_ATTACK] = PAD_TRIGGER_R,    [ACTION_SYSTEM_EXIT] = PAD_BUTTON_START | PAD_TRIGGER_Z,
};

static const u32 k_wiimote_map[ACTION_COUNT] = {
    [ACTION_ACTIVATE] = WPAD_BUTTON_A,       [ACTION_BACK] = WPAD_BUTTON_B,
    [ACTION_MENU] = WPAD_BUTTON_PLUS,        [ACTION_JUMP] = 0,
    [ACTION_TAB_PREV] = WPAD_BUTTON_1,       [ACTION_TAB_NEXT] = WPAD_BUTTON_2,
    [ACTION_UI_UP] = WPAD_BUTTON_UP,         [ACTION_UI_DOWN] = WPAD_BUTTON_DOWN,
    [ACTION_UI_LEFT] = WPAD_BUTTON_LEFT,     [ACTION_UI_RIGHT] = WPAD_BUTTON_RIGHT,
    [ACTION_ATTACK] = WPAD_BUTTON_B, /* for players who turn motion attacks off */
    [ACTION_SYSTEM_EXIT] = WPAD_BUTTON_HOME,
};

static const u32 k_nunchuk_map[ACTION_COUNT] = {
    [ACTION_ACTIVATE] = WPAD_BUTTON_A,       [ACTION_BACK] = WPAD_BUTTON_B,
    [ACTION_MENU] = WPAD_BUTTON_PLUS,        [ACTION_JUMP] = WPAD_NUNCHUK_BUTTON_C,
    [ACTION_TAB_PREV] = WPAD_BUTTON_1,       [ACTION_TAB_NEXT] = WPAD_BUTTON_2,
    [ACTION_UI_UP] = WPAD_BUTTON_UP,         [ACTION_UI_DOWN] = WPAD_BUTTON_DOWN,
    [ACTION_UI_LEFT] = WPAD_BUTTON_LEFT,     [ACTION_UI_RIGHT] = WPAD_BUTTON_RIGHT,
    [ACTION_ATTACK] = WPAD_BUTTON_B, /* for players who turn motion attacks off */
    [ACTION_SYSTEM_EXIT] = WPAD_BUTTON_HOME,
};

static const u32 k_classic_map[ACTION_COUNT] = {
    [ACTION_ACTIVATE] = WPAD_CLASSIC_BUTTON_A,    [ACTION_BACK] = WPAD_CLASSIC_BUTTON_B,
    [ACTION_MENU] = WPAD_CLASSIC_BUTTON_PLUS,     [ACTION_JUMP] = WPAD_CLASSIC_BUTTON_X,
    [ACTION_TAB_PREV] = WPAD_CLASSIC_BUTTON_ZL,   [ACTION_TAB_NEXT] = WPAD_CLASSIC_BUTTON_ZR,
    [ACTION_UI_UP] = WPAD_CLASSIC_BUTTON_UP,      [ACTION_UI_DOWN] = WPAD_CLASSIC_BUTTON_DOWN,
    [ACTION_UI_LEFT] = WPAD_CLASSIC_BUTTON_LEFT,  [ACTION_UI_RIGHT] = WPAD_CLASSIC_BUTTON_RIGHT,
    [ACTION_ATTACK] = WPAD_CLASSIC_BUTTON_FULL_R, [ACTION_SYSTEM_EXIT] = WPAD_CLASSIC_BUTTON_HOME,
};
/* clang-format on */

static u32 s_actions_now;
static u32 s_actions_prev;
static InputDevice s_last_device = INPUT_DEVICE_NONE;
static bool s_gamecube_connected;
static InputDevice s_wiimote_kind = INPUT_DEVICE_NONE; /* what's on Wii Remote channel 1 */
static InputPointer s_pointer;
static f32 s_move_x, s_move_y;
static f32 s_look_x, s_look_y;

/* Latest stick readings per device family, before choosing one. */
static f32 s_gc_x, s_gc_y, s_gc_cx, s_gc_cy;
static f32 s_wii_x, s_wii_y, s_wii_lx, s_wii_ly;

/* Attacks: Wii Remote swings, and button attacks charged by holding. */
static SwingDetector s_swing;
static bool s_motion_attacks = true;
static int s_attack_hold;
static bool s_attack_ready;
static SwingEvent s_attack_event;

static f32 apply_deadzone(f32 v)
{
    if (fabsf(v) < STICK_DEADZONE)
        return 0.0f;
    /* Rescale so movement starts at 0 just outside the deadzone. */
    f32 sign = v < 0.0f ? -1.0f : 1.0f;
    f32 out = (fabsf(v) - STICK_DEADZONE) / (1.0f - STICK_DEADZONE);
    return sign * (out > 1.0f ? 1.0f : out);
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

void input_init(void)
{
    PAD_Init();
    WPAD_Init();
    WPAD_SetDataFormat(WPAD_CHAN_0, WPAD_FMT_BTNS_ACC_IR);
    WPAD_SetVRes(WPAD_CHAN_0, 640, 480);
    swing_init(&s_swing);
}

/* Width of the extra canvas on each side in widescreen (see draw2d.h). */
static f32 canvas_extra_x(void)
{
    return video_is_widescreen() ? (480.0f * 16.0f / 9.0f - 640.0f) * 0.5f : 0.0f;
}

static void update_pointer(const WPADData *wd)
{
    /* Swinging the remote throws the IR camera around; hold the cursor
     * where it was until the swing settles. */
    if (swing_active(&s_swing))
        return;

    if (!wd || !wd->ir.valid) {
        s_pointer.valid = false;
        return;
    }

    /* IR is reported in 640x480 screen space; map it onto the UI canvas,
     * which is wider than 640 in widescreen (see draw2d.h). */
    f32 extra = canvas_extra_x();
    f32 raw_x = -extra + wd->ir.x * ((640.0f + 2.0f * extra) / 640.0f);
    f32 raw_y = wd->ir.y;

    if (!s_pointer.valid) {
        s_pointer.x = raw_x;
        s_pointer.y = raw_y;
    } else {
        f32 dx = raw_x - s_pointer.x;
        f32 dy = raw_y - s_pointer.y;
        if (fabsf(dx) > POINTER_DEADZONE || fabsf(dy) > POINTER_DEADZONE) {
            s_pointer.x += dx * POINTER_SMOOTHING;
            s_pointer.y += dy * POINTER_SMOOTHING;
        }
    }
    s_pointer.valid = true;
}

/* Pointer look: past the dead box in the middle of the screen, turn faster
 * the closer the cursor gets to the edge. */
static f32 edge_turn(f32 pos, f32 lo, f32 hi)
{
    f32 half = (hi - lo) * 0.5f;
    f32 n = clamp1((pos - (lo + half)) / half);
    if (fabsf(n) <= LOOK_BOX)
        return 0.0f;
    f32 sign = n < 0.0f ? -1.0f : 1.0f;
    return sign * (fabsf(n) - LOOK_BOX) / (1.0f - LOOK_BOX);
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
        if (s_pointer.valid && !swing_active(&s_swing)) {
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
        s_attack_hold++;
        return;
    }
    if (s_attack_hold > 0 && !s_attack_ready) {
        s_attack_event.type = attack_type_from_movement(s_move_x, s_move_y);
        s_attack_event.strength =
            s_attack_hold >= CHARGE_FRAMES ? 1.0f : (f32)s_attack_hold / CHARGE_FRAMES;
        s_attack_event.side = 0;
        s_attack_ready = true;
    }
    s_attack_hold = 0;
}

void input_update(void)
{
    s_attack_ready = false;

    s_actions_prev = s_actions_now;
    s_actions_now = 0;

    /* ---- GameCube controller, port 1 ---- */
    u32 gc_connected = PAD_ScanPads() & 1;
    s_gamecube_connected = gc_connected != 0;
    if (gc_connected) {
        u16 held = PAD_ButtonsHeld(0);
        u16 down = PAD_ButtonsDown(0);
        s_gc_x = clamp1(apply_deadzone(PAD_StickX(0) / GC_STICK_RANGE));
        s_gc_y = clamp1(apply_deadzone(PAD_StickY(0) / GC_STICK_RANGE));
        s_gc_cx = clamp1(apply_deadzone(PAD_SubStickX(0) / GC_STICK_RANGE));
        s_gc_cy = clamp1(apply_deadzone(PAD_SubStickY(0) / GC_STICK_RANGE));

        s_actions_now |= actions_from(k_gamecube_map, held);
        if (down != 0 || s_gc_x != 0.0f || s_gc_y != 0.0f || s_gc_cx != 0.0f || s_gc_cy != 0.0f)
            s_last_device = INPUT_DEVICE_GAMECUBE;
    } else {
        s_gc_x = s_gc_y = s_gc_cx = s_gc_cy = 0.0f;
    }

    /* ---- Wii Remote, channel 1, plus whatever is plugged into it ---- */
    WPAD_ScanPads();
    u32 exp_type = WPAD_EXP_NONE;
    bool wii_connected = (WPAD_Probe(WPAD_CHAN_0, &exp_type) == WPAD_ERR_NONE);
    s_wiimote_kind = INPUT_DEVICE_NONE;

    if (wii_connected) {
        WPADData *wd = WPAD_Data(WPAD_CHAN_0);
        u32 held = WPAD_ButtonsHeld(WPAD_CHAN_0);
        u32 down = WPAD_ButtonsDown(WPAD_CHAN_0);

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
        SwingEvent swing;
        if (swing_update(&s_swing, accel, &swing) && kind != INPUT_DEVICE_CLASSIC) {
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
        s_pointer.valid = false;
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
}

bool input_held(InputAction action)
{
    return (s_actions_now >> action) & 1u;
}

bool input_pressed(InputAction action)
{
    return ((s_actions_now & ~s_actions_prev) >> action) & 1u;
}

f32 input_move_x(void)
{
    return s_move_x;
}
f32 input_move_y(void)
{
    return s_move_y;
}
f32 input_look_x(void)
{
    return s_look_x;
}
f32 input_look_y(void)
{
    return s_look_y;
}

bool input_attack(SwingEvent *out)
{
    if (s_attack_ready && out)
        *out = s_attack_event;
    return s_attack_ready;
}

f32 input_attack_charge(void)
{
    return s_attack_hold >= CHARGE_FRAMES ? 1.0f : (f32)s_attack_hold / CHARGE_FRAMES;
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
    return s_last_device;
}

InputPointer input_pointer(void)
{
    /* Only show the cursor while a Wii Remote is the active device. */
    InputPointer p = s_pointer;
    if (s_last_device != INPUT_DEVICE_WIIMOTE && s_last_device != INPUT_DEVICE_WIIMOTE_NUNCHUK)
        p.valid = false;
    return p;
}

bool input_gamecube_connected(void)
{
    return s_gamecube_connected;
}

InputDevice input_wiimote_kind(void)
{
    return s_wiimote_kind;
}

const char *input_action_name(InputAction action)
{
    static const char *const k_names[ACTION_COUNT] = {
        [ACTION_ACTIVATE] = "Activate", [ACTION_BACK] = "Back",
        [ACTION_MENU] = "Menu",         [ACTION_JUMP] = "Jump",
        [ACTION_TAB_PREV] = "TabPrev",  [ACTION_TAB_NEXT] = "TabNext",
        [ACTION_UI_UP] = "Up",          [ACTION_UI_DOWN] = "Down",
        [ACTION_UI_LEFT] = "Left",      [ACTION_UI_RIGHT] = "Right",
        [ACTION_ATTACK] = "Attack",     [ACTION_SYSTEM_EXIT] = "Exit",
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

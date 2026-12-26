/*
 * input.h - device-independent input.
 *
 * Raw buttons from every supported controller are mapped to logical actions.
 * The game and UI only ever ask about actions. The device the player touched
 * most recently decides which button prompts are shown and whether the
 * pointer cursor is visible.
 */
#ifndef GUAR_INPUT_INPUT_H
#define GUAR_INPUT_INPUT_H

#include <gctypes.h>

#include "input/swing.h"

typedef enum InputDevice {
    INPUT_DEVICE_NONE = 0,
    INPUT_DEVICE_GAMECUBE,
    INPUT_DEVICE_WIIMOTE, /* Wii Remote with nothing attached */
    INPUT_DEVICE_WIIMOTE_NUNCHUK,
    INPUT_DEVICE_CLASSIC,
    INPUT_DEVICE_COUNT
} InputDevice;

/* Keep this under 32 entries: actions are stored as a bitset. */
typedef enum InputAction {
    ACTION_ACTIVATE = 0,
    ACTION_BACK,
    ACTION_MENU,
    ACTION_JUMP,
    ACTION_TAB_PREV,
    ACTION_TAB_NEXT,
    ACTION_UI_UP,
    ACTION_UI_DOWN,
    ACTION_UI_LEFT,
    ACTION_UI_RIGHT,
    ACTION_ATTACK,  /* button attack: hold to charge, release to swing */
    ACTION_JOURNAL, /* opens it */
    ACTION_QUESTS,  /* in it: its lists of quests and of topics */
    ACTION_TOPICS,
    ACTION_SHOW_ALL,      /* the quests that are over too */
    ACTION_DEBUG_OVERLAY, /* development: show or hide the debug overlay */
    ACTION_SYSTEM_EXIT,   /* development: return to the Homebrew Channel */
    ACTION_COUNT
} InputAction;

typedef struct InputPointer {
    bool valid;     /* false when no Wii Remote is aimed near the screen */
    bool on_screen; /* false while aiming past an edge (x, y then sit on that edge) */
    f32 x, y;       /* UI canvas coordinates */
    bool held;      /* held still because a swing is in progress */
} InputPointer;

void input_init(void);
void input_update(void); /* call once per frame */

/* Replaces this frame's stick, look, and held actions (1 << action) with
 * these, for scripted runs (scene/autotest.h), and hides the pointer. Call
 * after input_update(); presses are worked out against the last frame as
 * usual. */
void input_override(f32 move_x, f32 move_y, f32 look_x, f32 look_y, u32 actions);

bool input_held(InputAction action);
bool input_pressed(InputAction action); /* went down this frame */

/* What reads input from here to the end of the frame sees none: no
 * actions, sticks and look at rest, no attack (the pointer stays, for
 * drawing it). For what took this frame's input for itself (the console's
 * on-screen keyboard). Presses next frame are worked out as usual, so a
 * button held on through isn't pressed again. */
void input_consume(void);

/* Movement stick, -1..1, +y is forward. Uses the last-used device's stick. */
f32 input_move_x(void);
f32 input_move_y(void);

/* Camera turn rate, -1..1, +x turns right, +y looks up. Comes from the
 * C-stick, the Classic right stick, or, with a Wii Remote, from pointing
 * toward the edges of the screen (the middle of the screen is a dead zone,
 * so the cursor can aim without turning). */
f32 input_look_x(void);
f32 input_look_y(void);

/* True on the frame an attack is released, from a physical Wii Remote swing
 * or from releasing ACTION_ATTACK. Button attacks pick their type the way
 * Morrowind does: thrust when moving forward or back, slash when strafing,
 * chop when standing still; holding longer gives more strength. */
bool input_attack(SwingEvent *out);

/* The Wii Remote's current acceleration relative to the room, in g, gravity
 * removed: up, forward (where it points), sideways. For diagnostics. */
void input_motion(f32 out[3]);

/* 0..1 while ACTION_ATTACK is held, for drawing a wind-up. */
f32 input_attack_charge(void);

/* Motion attacks (Wii Remote swings) are on by default. */
void input_set_motion_attacks(bool enabled);
bool input_motion_attacks(void);

InputDevice input_last_device(void);

/* Makes input_last_device() say this device until called with
 * INPUT_DEVICE_NONE, for scripted runs that show each device's prompts. */
void input_override_device(InputDevice device);
InputPointer input_pointer(void);

/* Wii Remote reports received in the last second, for diagnostics. A real
 * remote sends roughly 100 a second (Dolphin's emulated one about 200); a
 * much lower number means its data is arriving late (Bluetooth trouble, a
 * low battery, or interference). */
int input_wiimote_reports_per_second(void);

const char *input_device_name(InputDevice device);
const char *input_action_name(InputAction action);
/* The button an action is on, for a device, as its label reads: "A",
 * "Start", "+", "ZL" ("" if it isn't bound there). For button prompts. */
const char *input_button_name(InputDevice device, InputAction action);

/* Connection status, for diagnostics. input_gamecube_ports(): bit n is set
 * when a GameCube controller is in port n + 1. input_gamecube_port(): the
 * port used most recently (0-3). input_wiimote_kind(): what is on Wii Remote
 * channel 1 (INPUT_DEVICE_NONE when nothing is). */
u32 input_gamecube_ports(void);
int input_gamecube_port(void);
InputDevice input_wiimote_kind(void);

/* A number that changes whenever a real controller does: a button, a stick,
 * or what's plugged into the Wii Remote. Scripted runs that work Dolphin's
 * controllers wait for it (scene/autotest.h, "pad"). */
u32 input_controllers_state(void);

#endif

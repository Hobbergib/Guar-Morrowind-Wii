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

typedef enum InputDevice {
    INPUT_DEVICE_NONE = 0,
    INPUT_DEVICE_GAMECUBE,
    INPUT_DEVICE_WIIMOTE,         /* Wii Remote with nothing attached */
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
    ACTION_SYSTEM_EXIT,  /* development: return to the Homebrew Channel */
    ACTION_COUNT
} InputAction;

typedef struct InputPointer {
    bool valid;  /* false when no Wii Remote is aimed at the screen */
    f32 x, y;    /* 640x480 UI canvas coordinates */
} InputPointer;

void input_init(void);
void input_update(void);   /* call once per frame */

bool input_held(InputAction action);
bool input_pressed(InputAction action);  /* went down this frame */

/* Movement stick, -1..1, +y is forward. Uses the last-used device's stick. */
f32 input_move_x(void);
f32 input_move_y(void);

InputDevice input_last_device(void);
InputPointer input_pointer(void);

const char *input_device_name(InputDevice device);

#endif

/*
 * main.c - first milestone: video, GX, and input working together.
 *
 * What you should see:
 *   - a dark panel inside the TV-safe area
 *   - four device tiles along the top; the last-used controller is highlighted
 *   - a square you move with the GameCube stick, Nunchuk, or Classic stick,
 *     which changes color while Activate is held
 *   - a cursor that follows the Wii Remote pointer
 * Exit: HOME on a Wii Remote/Classic, or Start+Z on a GameCube controller.
 */
#include <malloc.h>
#include <stdlib.h>

#include <gccore.h>

#include "core/arena.h"
#include "gfx/draw2d.h"
#include "gfx/video.h"
#include "input/input.h"

#define FRAME_ARENA_SIZE (256 * 1024)

static const GXColor k_panel     = { 0x3a, 0x2e, 0x24, 0xff };
static const GXColor k_border    = { 0xc8, 0xa8, 0x6a, 0xff };
static const GXColor k_tile_off  = { 0x55, 0x48, 0x3c, 0xff };
static const GXColor k_tile_on   = { 0xe0, 0xc0, 0x80, 0xff };
static const GXColor k_player    = { 0x70, 0xb0, 0xe0, 0xff };
static const GXColor k_player_on = { 0xf0, 0x80, 0x50, 0xff };
static const GXColor k_cursor    = { 0xff, 0xff, 0xff, 0xff };

static void draw_device_tiles(void)
{
    const f32 tile_w = 120.0f, tile_h = 48.0f, gap = 16.0f;
    const int count = INPUT_DEVICE_COUNT - 1; /* skip NONE */
    f32 total = count * tile_w + (count - 1) * gap;
    f32 x = (UI_WIDTH - total) * 0.5f;
    f32 y = UI_SAFE_Y + 24.0f;

    for (int d = 1; d < INPUT_DEVICE_COUNT; d++) {
        bool active = (input_last_device() == (InputDevice)d);
        draw2d_rect(x, y, tile_w, tile_h, active ? k_tile_on : k_tile_off);
        if (active)
            draw2d_rect_outline(x - 4, y - 4, tile_w + 8, tile_h + 8, 3, k_border);
        x += tile_w + gap;
    }
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    video_init();
    input_init();

    /* Per-frame scratch memory, reset every frame. */
    Arena frame_arena;
    arena_init(&frame_arena, "frame", memalign(32, FRAME_ARENA_SIZE), FRAME_ARENA_SIZE);

    f32 px = UI_WIDTH * 0.5f, py = UI_HEIGHT * 0.5f;
    const f32 player_size = 40.0f, speed = 5.0f;

    for (;;) {
        arena_reset(&frame_arena);
        input_update();

        if (input_pressed(ACTION_SYSTEM_EXIT))
            break;

        px += input_move_x() * speed;
        py -= input_move_y() * speed; /* stick up = screen up */

        /* Keep the square inside the safe area. */
        f32 min_x = UI_SAFE_X, max_x = UI_WIDTH - UI_SAFE_X - player_size;
        f32 min_y = UI_SAFE_Y, max_y = UI_HEIGHT - UI_SAFE_Y - player_size;
        if (px < min_x) px = min_x;
        if (px > max_x) px = max_x;
        if (py < min_y) py = min_y;
        if (py > max_y) py = max_y;

        video_begin_frame();
        draw2d_begin();

        draw2d_rect(UI_SAFE_X, UI_SAFE_Y, UI_WIDTH - 2 * UI_SAFE_X, UI_HEIGHT - 2 * UI_SAFE_Y, k_panel);
        draw2d_rect_outline(UI_SAFE_X, UI_SAFE_Y, UI_WIDTH - 2 * UI_SAFE_X, UI_HEIGHT - 2 * UI_SAFE_Y, 4, k_border);

        draw_device_tiles();

        draw2d_rect(px, py, player_size, player_size,
                    input_held(ACTION_ACTIVATE) ? k_player_on : k_player);

        InputPointer ptr = input_pointer();
        if (ptr.valid) {
            draw2d_rect(ptr.x - 10, ptr.y - 2, 20, 4, k_cursor);
            draw2d_rect(ptr.x - 2, ptr.y - 10, 4, 20, k_cursor);
        }

        video_end_frame();
    }

    /* Returning from main goes back to the loader (e.g. the Homebrew Channel). */
    return 0;
}

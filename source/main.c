/*
 * main.c - input and rendering test scene.
 *
 * What you should see:
 *   - a dark panel inside the TV-safe area
 *   - four labeled device tiles along the top; the last-used controller is
 *     highlighted
 *   - status text: which controllers are connected, which actions are held,
 *     stick values, the pointer position, and the last attack
 *   - a square you move with the GameCube stick, Nunchuk, or Classic stick,
 *     which changes color while Activate is held
 *   - a cursor that follows the Wii Remote pointer
 *   - an attack flash in the middle of the screen when you swing the Wii
 *     Remote or release Attack: a wide bar for a slash (offset toward the
 *     swing's side), a tall bar for a chop, a square for a thrust; brighter
 *     and bigger for stronger attacks
 *   - a charge bar in the status text while Attack is held
 *   - a look indicator in the bottom-right corner (C-stick, Classic right
 *     stick, or pointing the Wii Remote toward the screen edges)
 *   - the debug overlay in the bottom-left corner (gfx/debugoverlay.h):
 *     build, storage, arenas, draw calls, frame times, and the frame-time bar
 *   - the debug console (core/console.h) over the top of the screen when
 *     opened with ` or F1 on a USB keyboard
 * Two more pages: a cell to fly through (scene/cellview.h), which opens
 * first when the pack has cells, and the model viewer (scene/modelviewer.h).
 * Start (GameCube) or + steps through the pages that have something to show.
 * Exit: HOME on a Wii Remote/Classic, or Start+Z on a GameCube controller.
 */
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <gccore.h>
#include <ogc/lwp_watchdog.h>

#include "core/arena.h"
#include "core/buildinfo.h"
#include "core/console.h"
#include "core/diskbench.h"
#include "core/frametime.h"
#include "core/hitch.h"
#include "audio/music.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "core/logfile.h"
#include "core/settingsfile.h"
#include "core/storage.h"
#include "gfx/consoleview.h"
#include "gfx/debugoverlay.h"
#include "gfx/debugtext.h"
#include "gfx/draw2d.h"
#include "gfx/font.h"
#include "gfx/screenshot.h"
#include "gfx/video.h"
#include "input/input.h"
#include "input/keyboard.h"
#include "scene/actors.h"
#include "scene/assets.h"
#include "scene/autotest.h"
#include "scene/cellview.h"
#include "scene/model.h"
#include "scene/modelviewer.h"
#include "scene/perfprobe.h"
#include "scene/wireframe.h"
#include "script/localscripts.h"
#include "script/scriptrun.h"
#include "script/scriptstore.h"
#include "ui/buttonicon.h"
#include "ui/consolepad.h"
#include "ui/loadscreen.h"
#include "ui/uiskin.h"
#include "ui/uitext.h"
#include "ui/msgbox.h"
#include "ui/menu.h"
#include "ui/msgboxview.h"
#include "world/worldsave.h"

#define FRAME_ARENA_SIZE (256 * 1024)

static const GXColor k_panel = { 0x3a, 0x2e, 0x24, 0xff };
static const GXColor k_border = { 0xc8, 0xa8, 0x6a, 0xff };
static const GXColor k_tile_off = { 0x55, 0x48, 0x3c, 0xff };
static const GXColor k_tile_on = { 0xe0, 0xc0, 0x80, 0xff };
static const GXColor k_player = { 0x70, 0xb0, 0xe0, 0xff };
static const GXColor k_player_on = { 0xf0, 0x80, 0x50, 0xff };
static const GXColor k_cursor = { 0xff, 0xff, 0xff, 0xff };
static const GXColor k_attack = { 0xf0, 0xe0, 0xb0, 0xff };
static const GXColor k_dark = { 0x24, 0x1c, 0x16, 0xff };
static const GXColor k_text = { 0xf0, 0xe6, 0xd2, 0xff };
static const GXColor k_text_dim = { 0xb0, 0xa0, 0x88, 0xff };

/* Status text layout (scale-2 text is 16 pixels per character). */
#define TEXT_X (UI_SAFE_X + 16.0f)
#define TEXT_Y 116.0f
#define TEXT_W (UI_WIDTH - 2.0f * TEXT_X)

#define ATTACK_FLASH_FRAMES 30

static u64 s_start_ticks;

/* The log's clock: seconds since start-up. */
static double seconds_since_start(void)
{
    return ticks_to_microsecs(gettime() - s_start_ticks) / 1e6;
}

/* The frame profiler's clock (core/hitch.h). */
static uint64_t now_us(void)
{
    return ticks_to_microsecs(gettime());
}

static void draw_device_tiles(void)
{
    const f32 tile_w = 120.0f, tile_h = 48.0f, gap = 16.0f;
    const int count = INPUT_DEVICE_COUNT - 1; /* skip NONE */
    f32 total = count * tile_w + (count - 1) * gap;
    f32 x = (UI_WIDTH - total) * 0.5f;
    f32 y = UI_SAFE_Y + 24.0f;

    static const char *const k_labels[INPUT_DEVICE_COUNT] = {
        [INPUT_DEVICE_GAMECUBE] = "GameCube",
        [INPUT_DEVICE_WIIMOTE] = "Wii Remote",
        [INPUT_DEVICE_WIIMOTE_NUNCHUK] = "+ Nunchuk",
        [INPUT_DEVICE_CLASSIC] = "Classic",
    };

    for (int d = 1; d < INPUT_DEVICE_COUNT; d++) {
        bool active = (input_last_device() == (InputDevice)d);
        draw2d_rect(x, y, tile_w, tile_h, active ? k_tile_on : k_tile_off);
        if (active)
            draw2d_rect_outline(x - 4, y - 4, tile_w + 8, tile_h + 8, 3, k_border);

        uitext_draw_centered(x + tile_w * 0.5f, y + (tile_h - uitext_line_height()) * 0.5f,
                             active ? k_dark : k_text, k_labels[d]);
        x += tile_w + gap;
    }
}

static void draw_charge_bar(f32 x, f32 y)
{
    f32 charge = input_attack_charge();
    if (charge <= 0.0f)
        return;
    const f32 w = 200.0f, h = 10.0f;
    uitext_draw(x, y, -1.0f, k_text, "Charge");
    f32 top = y + (uitext_line_height() - h) * 0.5f;
    draw2d_rect(x + 112.0f, top, w, h, k_dark);
    draw2d_rect(x + 112.0f, top, w * charge, h, k_attack);
}

/* The actions currently held, as "Activate Attack", or "-" for none. */
static void held_actions(char *out, size_t size)
{
    size_t len = 0;
    out[0] = '\0';
    for (int a = 0; a < ACTION_COUNT && len + 1 < size; a++) {
        if (input_held((InputAction)a))
            len += snprintf(out + len, size - len, "%s%s", len ? " " : "", input_action_name(a));
    }
    if (len == 0)
        snprintf(out, size, "-");
}

/* Seconds of play, for the animations models play by themselves
 * (model_set_clock). */
static double s_play_seconds;

/* The strongest motion of the last second, so quick swings stay readable. */
static f32 s_motion_peak[3];
static int s_motion_peak_age;

static void update_motion_peak(void)
{
    f32 now[3];
    input_motion(now);
    f32 now_mag = now[0] * now[0] + now[1] * now[1] + now[2] * now[2];
    f32 peak_mag = s_motion_peak[0] * s_motion_peak[0] + s_motion_peak[1] * s_motion_peak[1] +
                   s_motion_peak[2] * s_motion_peak[2];
    if (now_mag >= peak_mag || ++s_motion_peak_age > 60) {
        for (int i = 0; i < 3; i++)
            s_motion_peak[i] = now[i];
        s_motion_peak_age = 0;
    }
}

static void draw_status(const SwingEvent *last_attack)
{
    char held[128];
    held_actions(held, sizeof held);

    InputDevice remote = input_wiimote_kind();
    InputPointer ptr = input_pointer();
    f32 y = TEXT_Y;

    y += uitext_printf(TEXT_X, y, TEXT_W, k_text, "Using: %s",
                       input_device_name(input_last_device()));
    char ports[16] = "-";
    u32 connected = input_gamecube_ports();
    for (int p = 0, len = 0; p < 4; p++) {
        if (connected & (1u << p))
            len += snprintf(ports + len, sizeof ports - len, "%s%d", len ? " " : "", p + 1);
    }
    y += uitext_printf(TEXT_X, y, TEXT_W, k_text, "GameCube ports: %s", ports);
    y += uitext_printf(TEXT_X, y, TEXT_W, k_text, "Wii Remote 1: %s",
                       remote == INPUT_DEVICE_NONE ? "-" : input_device_name(remote));
    if (!keyboard_available())
        y += uitext_draw(TEXT_X, y, TEXT_W, k_text, "Keyboard: no driver");
    else if (keyboard_connected())
        y += uitext_draw(TEXT_X, y, TEXT_W, k_text, "Keyboard: ` opens the console");
    else
        y += uitext_draw(TEXT_X, y, TEXT_W, k_text, "Keyboard: -");
    y += uitext_printf(TEXT_X, y, TEXT_W, k_text, "Held: %s", held);
    y += uitext_printf(TEXT_X, y, TEXT_W, k_text, "Move %+.2f %+.2f  Look %+.2f %+.2f",
                       input_move_x(), input_move_y(), input_look_x(), input_look_y());
    if (ptr.valid)
        y += uitext_printf(TEXT_X, y, TEXT_W, k_text, "Pointer: %.0f, %.0f%s", ptr.x, ptr.y,
                           ptr.held ? " (held: swing)" : (ptr.on_screen ? "" : " (edge)"));
    else
        y += uitext_draw(TEXT_X, y, TEXT_W, k_text, "Pointer: -");
    if (last_attack->type == ATTACK_NONE)
        y += uitext_draw(TEXT_X, y, TEXT_W, k_text, "Last attack: -");
    else
        y += uitext_printf(TEXT_X, y, TEXT_W, k_text, "Last attack: %s %d%%",
                           attack_type_name(last_attack->type),
                           (int)(last_attack->strength * 100.0f + 0.5f));
    if (last_attack->swung) {
        y += uitext_printf(TEXT_X + 16.0f, y, TEXT_W, k_text_dim,
                           "push (g): forward %+.2f  up %+.2f  side %+.2f", last_attack->forward,
                           last_attack->up, last_attack->sideways);
    }
    y += uitext_printf(TEXT_X + 16.0f, y, TEXT_W, k_text_dim,
                       "motion peak (g): forward %+.2f  up %+.2f  side %+.2f", s_motion_peak[1],
                       s_motion_peak[0], s_motion_peak[2]);
    draw_charge_bar(TEXT_X, y + 4.0f);
}

/* Shows the most recent attack, fading out over ATTACK_FLASH_FRAMES. */
static void draw_attack_flash(const SwingEvent *ev, int frames_left)
{
    if (frames_left <= 0 || ev->type == ATTACK_NONE)
        return;

    f32 fade = (f32)frames_left / ATTACK_FLASH_FRAMES;
    f32 size = 0.5f + 0.5f * ev->strength;
    GXColor c = k_attack;
    c.a = (u8)(255.0f * fade);

    const f32 cx = UI_WIDTH * 0.5f, cy = UI_HEIGHT * 0.5f + 40.0f;
    switch (ev->type) {
    case ATTACK_SLASH: {
        f32 w = 240.0f * size, h = 16.0f;
        draw2d_rect(cx - w * 0.5f + ev->side * 40.0f, cy - h * 0.5f, w, h, c);
        break;
    }
    case ATTACK_CHOP: {
        f32 w = 16.0f, h = 180.0f * size;
        draw2d_rect(cx - w * 0.5f, cy - h * 0.5f, w, h, c);
        break;
    }
    case ATTACK_THRUST: {
        f32 d = 90.0f * size;
        draw2d_rect_outline(cx - d * 0.5f, cy - d * 0.5f, d, d, 8.0f, c);
        break;
    }
    default: break;
    }
}

static void draw_pointer(void)
{
    InputPointer ptr = input_pointer();
    if (ptr.valid) {
        draw2d_rect(ptr.x - 10, ptr.y - 2, 20, 4, k_cursor);
        draw2d_rect(ptr.x - 2, ptr.y - 10, 4, 20, k_cursor);
    }
}

static void draw_look_indicator(void)
{
    const f32 box = 64.0f, dot = 10.0f;
    f32 x = UI_WIDTH - UI_SAFE_X - box - 16.0f;
    f32 y = UI_HEIGHT - UI_SAFE_Y - box - 16.0f;
    draw2d_rect(x, y, box, box, k_dark);
    draw2d_rect_outline(x, y, box, box, 2.0f, k_border);
    f32 dx = input_look_x() * (box - dot) * 0.5f;
    f32 dy = -input_look_y() * (box - dot) * 0.5f;
    draw2d_rect(x + (box - dot) * 0.5f + dx, y + (box - dot) * 0.5f + dy, dot, dot, k_attack);
}

/* Diagnostics for drawing that goes wrong and stays wrong. */
static void cmd_memcheck(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    cellview_memcheck();
    assets_memcheck();
}

static void cmd_gxreset(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    video_restore_state();
    log_info("guar", "gxreset: the GPU's start-up state is set again");
    console_print("the GPU's start-up state is set again");
}

/* Guar's pages; the main menu (Start or +) goes to the others. */
typedef enum Page { PAGE_CELL, PAGE_VIEWER, PAGE_INPUT, PAGE_COUNT } Page;

static bool page_available(Page page)
{
    switch (page) {
    case PAGE_CELL: return cellview_has_cells();
    case PAGE_VIEWER: return modelviewer_has_models();
    default: return true;
    }
}

static const char *page_name(Page page)
{
    switch (page) {
    case PAGE_CELL: return "Cell view";
    case PAGE_VIEWER: return "Model viewer";
    default: return "Input test";
    }
}

/* Opens the main menu, offering the pages besides this one. */
static void open_menu(Page current)
{
    const char *names[PAGE_COUNT];
    int numbers[PAGE_COUNT];
    int count = 0;
    for (int p = 0; p < PAGE_COUNT; p++) {
        if (p == (int)current || !page_available((Page)p))
            continue;
        names[count] = page_name((Page)p);
        numbers[count++] = p;
    }
    menu_set_pages(names, numbers, count);
    menu_open();
}

/* While the GPU draws the frame: what creatures and people do next
 * (scene/actors.h), leaving some of the frame for the rest. */
#define FRAME_SPARE_MS 1.5f

static void while_drawing(void)
{
    actors_think(frametime_so_far(), video_frame_seconds() * 1000.0f - FRAME_SPARE_MS);
    hitch_mark("thinking");
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    video_init();
    debugtext_init();
    buttonicon_init();
    console_reset();
    console_print("Guar debug console. Type help for commands; Esc or ` closes it.");

    s_start_ticks = gettime();
    SYS_STDIO_Report(true); /* stdout goes to Dolphin's log */
    log_init(seconds_since_start, true);
    logfile_init_threads(); /* before any other thread starts */
    log_info("guar", "starting build %s (" __DATE__ " " __TIME__ ")", buildinfo_version());
    video_log_mode();
    storage_init();
    diskbench_init();
    logfile_start();
    gamedata_init();
    font_init();          /* the game's font and the menus', from the pack */
    uitext_load_colors(); /* the menus' colours, from the pack */
    loadscreen_init();    /* before cellview_init(): the start shows a splash */
    uiskin_init();        /* the game's window textures, from the pack */
    scriptrun_init();     /* the game's globals and compiled scripts */

    input_init();
    keyboard_init();
    debugoverlay_init();
    model_init();
    assets_init();
    modelviewer_init();
    cellview_init();
    actors_init();
    video_set_meanwhile_hook(while_drawing);
    perfprobe_init();
    screenshot_init();
    music_init();
    worldsave_init();
    console_add_command("memcheck", "memcheck          check that loaded models haven't changed",
                        cmd_memcheck);
    console_add_command("gxreset", "gxreset           set the GPU's start-up state again",
                        cmd_gxreset);
    settingsfile_load(); /* after every module has registered its settings */
    cellview_start();    /* where the game starts is a setting */
    autotest_init();
    log_flush();
    frametime_init(video_refresh_hz());
    hitch_init(now_us);

    /* Per-frame scratch memory, reset every frame. */
    Arena frame_arena;
    arena_init(&frame_arena, "frame", memalign(32, FRAME_ARENA_SIZE), FRAME_ARENA_SIZE);
    debugoverlay_track_arena(&frame_arena);
    debugoverlay_track_arena(assets_summary());
    debugoverlay_track_arena(cellview_arena());
    debugoverlay_track_arena(scriptstore_arena());
    Page page = cellview_has_cells()       ? PAGE_CELL
                : modelviewer_has_models() ? PAGE_VIEWER
                                           : PAGE_INPUT;

    f32 px = UI_WIDTH * 0.5f, py = UI_HEIGHT * 0.5f;
    const f32 player_size = 40.0f, speed = 5.0f;

    SwingEvent last_attack = { .type = ATTACK_NONE };
    int attack_flash = 0;

    for (;;) {
        frametime_begin();
        hitch_begin(frametime_get()->cpu_ms, frametime_get()->gpu_ms,
                    video_frame_seconds() * 1000.0f);
        if (page == PAGE_CELL && loadscreen_active())
            hitch_skip(); /* behind the loading screen: nothing to see stutter */
        arena_reset(&frame_arena);
        font_update(); /* a menu font just chosen in Options */
        input_update();
        autotest_frame(); /* a scripted run stands in for the controller */
        keyboard_update();
        music_update();
        hitch_mark("input");
        log_drain(); /* what other threads logged */
        hitch_mark("log");
        assets_maintain(); /* the GPU is idle: video_end_frame() waited for it */
        hitch_mark("assets");
        wireframe_begin_frame();
        debugoverlay_update();

        /* Not while typing on the console's keyboard: Dolphin's default
         * keys put the Wii Remote's HOME on Enter. */
        if ((input_pressed(ACTION_SYSTEM_EXIT) && !consolepad_is_open()) || autotest_finished())
            break;
        /* The menu: the page waits while it's open, and on the frame it
         * closes, so the button that closed it doesn't reach the game. */
        bool paused = menu_is_open();
        if (menu_is_open()) {
            int to = 0;
            MenuEvent event = menu_update(&to);
            if (event == MENU_EVENT_EXIT)
                break;
            if (event == MENU_EVENT_PAGE)
                page = (Page)to;
            if (event == MENU_EVENT_CONSOLE)
                consolepad_open();
        } else if (msgbox_is_open()) {
            msgboxview_update(); /* takes the controller until it's answered */
        } else if (consolepad_is_open()) {
            consolepad_update(); /* takes the controller: the game goes on without it */
        } else if (input_pressed(ACTION_MENU) && !console_is_open()) {
            open_menu(page);
        }
        video_set_in_world(page == PAGE_CELL);
        video_pace(frametime_get()->busy_ms, frametime_get()->frame_ms);
        frametime_set_refreshes(video_refreshes_per_frame());
        if (page == PAGE_CELL)
            perfprobe_frame(); /* before anything draws */
        else
            perfprobe_stop();
        /* Engine::go: the rendering simulation time moves on by the frame
         * (at most 0.2 s) unless the game is paused (the menu; the console
         * and a message box with buttons, as game time) or a place is
         * loading (OpenMW's loading screen holds its main loop): animations
         * models play by themselves run by it (scene/animkeys.h). */
        if (!paused && !console_is_open() && !msgbox_is_open() &&
            (page != PAGE_CELL || cellview_in_world()))
            s_play_seconds += fminf(video_elapsed_seconds(), 0.2f);
        model_set_clock(s_play_seconds);
        if (page == PAGE_VIEWER && !paused)
            modelviewer_update();
        hitch_mark("menus");
        if (page == PAGE_CELL && !paused) {
            cellview_update();
            hitch_mark("moving");
            localscripts_update(); /* the objects' scripts, then the global ones */
            hitch_mark("scripts");
        }

        update_motion_peak();

        SwingEvent attack;
        if (input_attack(&attack)) {
            last_attack = attack;
            attack_flash = ATTACK_FLASH_FRAMES;
        } else if (attack_flash > 0) {
            attack_flash--;
        }

        if (!paused) {
            px += input_move_x() * speed;
            py -= input_move_y() * speed; /* stick up = screen up */
        }

        /* Keep the square inside the safe area. */
        f32 min_x = UI_SAFE_X, max_x = UI_WIDTH - UI_SAFE_X - player_size;
        f32 min_y = UI_SAFE_Y, max_y = UI_HEIGHT - UI_SAFE_Y - player_size;
        if (px < min_x)
            px = min_x;
        if (px > max_x)
            px = max_x;
        if (py < min_y)
            py = min_y;
        if (py > max_y)
            py = max_y;

        video_begin_frame();
        if (page != PAGE_CELL)
            video_reset_clear_color(); /* the cell page sets its fog color */
        if (page != PAGE_INPUT) {
            if (page == PAGE_CELL)
                cellview_draw_3d();
            else
                modelviewer_draw_3d();
            hitch_mark("draw 3D");
            draw2d_begin();
            if (menu_is_open())
                ; /* the menu hides the page's own text, as OpenMW's hides the HUD */
            else if (page == PAGE_CELL)
                cellview_draw_2d(TEXT_X, UI_SAFE_Y + 16.0f);
            else
                modelviewer_draw_2d(TEXT_X, UI_SAFE_Y + 16.0f);
            /* Over the page, under the console and menus. A place loads
             * on the cell page only (cellview_update), so its screen waits
             * there; the splash command's previews show on either page. */
            if (page == PAGE_CELL || !loadscreen_active())
                loadscreen_draw();
            /* The menus hide the debug text too: nothing shows through them. */
            if (!menu_is_open())
                debugoverlay_draw();
            consoleview_draw();
            consolepad_draw();
            msgboxview_draw(); /* over the console: it has the controller */
            menu_draw();
            draw_pointer();
            hitch_mark("draw 2D");
            video_end_frame();
            continue;
        }
        draw2d_begin();

        draw2d_rect(UI_SAFE_X, UI_SAFE_Y, UI_WIDTH - 2 * UI_SAFE_X, UI_HEIGHT - 2 * UI_SAFE_Y,
                    k_panel);
        draw2d_rect_outline(UI_SAFE_X, UI_SAFE_Y, UI_WIDTH - 2 * UI_SAFE_X,
                            UI_HEIGHT - 2 * UI_SAFE_Y, 4, k_border);

        draw_device_tiles();
        draw_status(&last_attack);
        draw_look_indicator();
        debugoverlay_draw();
        draw_attack_flash(&last_attack, attack_flash);

        draw2d_rect(px, py, player_size, player_size,
                    input_held(ACTION_ACTIVATE) ? k_player_on : k_player);

        menu_draw();
        consoleview_draw();
        consolepad_draw();
        msgboxview_draw(); /* a console line's question: it has the controller */
        draw_pointer();

        video_end_frame();
    }

    debugoverlay_log_arenas();
    assets_report();
    hitch_log();
    log_info("guar", "exiting");
    log_flush();
    keyboard_shutdown();
    music_shutdown();
    screenshot_shutdown();
    cellview_shutdown(); /* the loaders read the pack; the cell loader waits on assets */
    assets_shutdown();
    gamedata_shutdown();
    logfile_shutdown();
    storage_shutdown();

    /* Returning from main goes back to the loader (e.g. the Homebrew Channel). */
    return 0;
}

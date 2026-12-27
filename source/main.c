/*
 * main.c - start-up, the main loop and shut-down.
 *
 * Guar has two pages: a cell to walk or fly through (scene/cellview.h),
 * which is the game, and the model viewer (scene/modelviewer.h). Over them
 * come the main menu (ui/menu.h: Start on a GameCube controller, or +), with
 * Options and the input test, the console (core/console.h: ` or F1 on a USB
 * keyboard) and the debug overlay (gfx/debugoverlay.h). Without cells or
 * models to show it starts in the input test.
 * Exit: from the main menu, HOME on a Wii Remote or Classic Controller, or
 * Start+Z on a GameCube controller.
 */
#include <malloc.h>
#include <math.h>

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
#include "game/inventory.h"
#include "game/talking.h"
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
#include "ui/guimode.h"
#include "ui/journalview.h"
#include "ui/loadscreen.h"
#include "ui/uiskin.h"
#include "ui/uitext.h"
#include "ui/msgbox.h"
#include "ui/menu.h"
#include "ui/msgboxview.h"
#include "ui/talkview.h"
#include "world/gmst.h"
#include "world/worldsave.h"

#define FRAME_ARENA_SIZE (256 * 1024)
#define GMST_NAME        "pack/gmst.bin"

static const GXColor k_cursor = { 0xff, 0xff, 0xff, 0xff };

/* Where the pages' own text begins. */
#define TEXT_X (UI_SAFE_X + 16.0f)
#define TEXT_Y (UI_SAFE_Y + 16.0f)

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

/* Seconds of play, for the animations models play by themselves
 * (model_set_clock). */
static double s_play_seconds;

static void draw_pointer(void)
{
    InputPointer ptr = input_pointer();
    if (ptr.valid) {
        draw2d_rect(ptr.x - 10, ptr.y - 2, 20, 4, k_cursor);
        draw2d_rect(ptr.x - 2, ptr.y - 10, 4, 20, k_cursor);
    }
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

static void load_game_settings(void)
{
    size_t size = 0;
    const void *file = gamedata_load_kept(GMST_NAME, "game settings", &size);
    if (!file || !gmst_open(file, size))
        log_info("guar", "no " GMST_NAME " in the pack: Morrowind.esm's settings instead");
}

/* Guar's pages; the main menu (Start or +) goes to the other. */
typedef enum Page { PAGE_CELL, PAGE_VIEWER, PAGE_COUNT } Page;

static bool page_available(Page page)
{
    return page == PAGE_CELL ? cellview_has_cells() : modelviewer_has_models();
}

static const char *page_name(Page page)
{
    return page == PAGE_CELL ? "Cell view" : "Model viewer";
}

/* What the main menu offers besides this page. */
static void offer_pages(Page current)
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
    load_game_settings();
    scriptrun_init(); /* the game's globals and compiled scripts */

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
    inventory_init();
    talking_init();
    talkview_init();
    journalview_init();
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
    Page page = PAGE_CELL;
    if (!page_available(page)) {
        if (page_available(PAGE_VIEWER)) {
            page = PAGE_VIEWER;
        } else {
            offer_pages(page);
            menu_open_inputtest();
        }
    }

    for (;;) {
        frametime_begin();
        hitch_begin(frametime_get()->cpu_ms, frametime_get()->gpu_ms,
                    video_frame_seconds() * 1000.0f);
        if (page == PAGE_CELL && (loadscreen_active() || guimode_covered()))
            hitch_skip(); /* behind the loading screen or a window nothing moves to see stutter */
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
        if (!menu_is_open() && !guimode_covered())
            debugoverlay_update(); /* these hide it, so its buttons do nothing in them */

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
        } else if (talking_is_open() && !consolepad_is_open()) {
            talkview_update(); /* and so does a talk, until it's over */
        } else if (journalview_is_open() && !consolepad_is_open()) {
            journalview_update();
        } else if (consolepad_is_open()) {
            consolepad_update(); /* takes the controller: the game goes on without it */
        } else if (input_pressed(ACTION_MENU) && !console_is_open()) {
            offer_pages(page);
            menu_open();
        } else if (input_pressed(ACTION_JOURNAL) && page == PAGE_CELL && !console_is_open() &&
                   cellview_playing()) {
            journalview_open();
            input_consume(); /* the same button turns its pages */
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
         * and the game's windows, as game time) or a place is
         * loading (OpenMW's loading screen holds its main loop): animations
         * models play by themselves run by it (scene/animkeys.h). */
        if (!paused && !console_is_open() && !guimode_window() &&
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
            talking_update();
            hitch_mark("scripts");
        }

        video_begin_frame();
        if (page != PAGE_CELL)
            video_reset_clear_color(); /* the cell page sets its fog color */
        if (page == PAGE_CELL)
            cellview_draw_3d();
        else
            modelviewer_draw_3d();
        hitch_mark("draw 3D");
        draw2d_begin();
        if (menu_is_open())
            ; /* the menu hides the page's own text, as OpenMW's hides the HUD */
        else if (page == PAGE_CELL)
            cellview_draw_2d(TEXT_X, TEXT_Y);
        else
            modelviewer_draw_2d(TEXT_X, TEXT_Y);
        /* Over the page, under the console and menus. A place loads
         * on the cell page only (cellview_update), so its screen waits
         * there; the splash command's previews show on either page. */
        if (page == PAGE_CELL || !loadscreen_active())
            loadscreen_draw();
        /* The menus and the game's windows hide the debug text too: nothing
         * shows through them. */
        if (!menu_is_open() && !guimode_covered())
            debugoverlay_draw();
        if (page == PAGE_CELL) { /* the console goes over them */
            journalview_draw();
            if (journalview_is_open() && !menu_is_open())
                cellview_draw_message(); /* as OpenMW's are over its windows */
            talkview_draw();
        }
        consoleview_draw();
        consolepad_draw();
        msgboxview_draw(); /* over the console: it has the controller */
        menu_draw();
        draw_pointer();
        hitch_mark("draw 2D");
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

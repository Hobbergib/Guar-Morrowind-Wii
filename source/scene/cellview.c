#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "core/console.h"
#include "core/gamedata.h"
#include "core/hitch.h"
#include "core/log.h"
#include "core/pack.h"
#include "core/settings.h"
#include "gfx/debugoverlay.h"
#include "gfx/debugtext.h"
#include "gfx/draw2d.h"
#include "gfx/font.h"
#include "gfx/fontlayout.h"
#include "gfx/video.h"
#include "game/talking.h"
#include "input/input.h"
#include "scene/cell.h"
#include "scene/cellpick.h"
#include "scene/cellview.h"
#include "scene/doors.h"
#include "scene/facing.h"
#include "scene/gcl.h"
#include "scene/headbob.h"
#include "scene/model.h"
#include "scene/player.h"
#include "scene/strays.h"
#include "scene/terrain.h"
#include "scene/actors.h"
#include "scene/actorsettle.h"
#include "script/localscripts.h"
#include "script/scriptvm.h"
#include "ui/guimode.h"
#include "ui/loadscreen.h"
#include "ui/uitext.h"
#include "world/cellslots.h"

#define CELLS_LIST   "pack/cells.txt"
#define EXT_NAMES    "pack/extnames.txt" /* exteriors without a cell file: their names */
#define DEFAULT_CELL "Seyda Neen, Census and Excise Office"
#define START_X      (-2) /* Seyda Neen, outside: coe -2 -9 */
#define START_Y      (-9)
#define CELL_SIZE    8192.0f /* an exterior cell, in game units */

/* Camera, in Morrowind units (about 1.4 cm) and radians per second. */
#define MOVE_SPEED    400.0f
#define FAST_FACTOR   4.0f
#define TURN_SPEED    2.2f
#define MAX_PITCH     1.5f
#define FIELD_OF_VIEW 60.0f /* vertical, degrees: OpenMW's default */
#define NEAR_PLANE    5.0f

/* The projection's far plane goes past everything that can be drawn: an
 * object is culled only once it's wholly past the view distance, so it
 * reaches at most twice its radius further. The GPU's clipping at the far
 * plane costs a lot on the Wii (Vivec: 4-5 ms a frame of triangles
 * crossing it, against 0.1-0.2 ms at the near plane), so nothing should
 * cross it. Fog ends at the view distance, so what's beyond is fog-colored
 * anyway. */
#define FAR_SLACK 64.0f

/* Outside, the 3x3 around the camera is checked when the camera enters
 * another cell, and every this many frames (a slot may have come free). The
 * camera must be this far into another cell before the 3x3 moves, so
 * hovering at a border doesn't unload and reload a row; under the 2048
 * units the 3x3 has to spare at the default view distance (8192 - 6144). */
#define STREAM_EVERY  15
#define BORDER_MARGIN 512.0f

/* Loading ahead: when the camera, at its speed, will move the 3x3 past a
 * side within PRELOAD_LEAD times how long a row takes to load (three cells
 * at cellslots_load_ms(), so a slow drive starts earlier) plus
 * PRELOAD_SLACK seconds, the row past that side is loaded into spare
 * slots; heading for two sides at once (diagonally), the row past the
 * sooner one, the corner, and the other row's two cells by the corner, so
 * the 3x3 finds its new cells loaded whether it moves straight or
 * diagonally. Below PRELOAD_MIN_SPEED (units a second) the camera counts
 * as still. A side already chosen stays chosen until it's PRELOAD_KEEP
 * times the lead away, and which of two sides comes first only changes
 * when it's sooner by PRELOAD_SWITCH seconds, so a wavering heading doesn't
 * flip them back and forth. */
#define PRELOAD_LEAD      2.0f
#define PRELOAD_SLACK     1.0f
#define PRELOAD_MIN_SPEED 50.0f
#define PRELOAD_KEEP      1.5f
#define PRELOAD_SWITCH    0.5f
#define AHEAD_MAX         (CELLSLOTS_SLOTS - 9)

/* How far the camera sees: the far plane and where fog ends. A little
 * under OpenMW's default viewing distance (7168), to be tuned with terrain
 * in Phase 4 ("set view.distance"). Exteriors have no weather yet, so
 * their fog is a plain grey-blue from halfway out. */
static float s_view_distance = 6144.0f;

/* Heavy places (the 3x3's placed objects over view.heavy_triangles: Raven
 * Rock) and snowy regions (foggy in the game) see less far: while one is
 * in the 3x3, the view distance eases to view.short_distance over a couple
 * of seconds, so the fog doesn't jump at a border. */
static float s_short_distance = 3072.0f;
static int s_heavy_triangles = 500000;
static f32 s_short; /* 0 to 1: how far the short distance has taken over */
#define SHORT_FADE_SECONDS 2.0f

/* Debug: the share of the screen's width and height the 3D view fills, to
 * time the GPU's pixel work apart from its vertices (perf). */
static float s_viewport = 1.0f;
static const GXColor k_exterior_fog = { 0x84, 0x94, 0xa4, 0xff };

static const GXColor k_text = { 0xf0, 0xe6, 0xd2, 0xff };
static const GXColor k_text_dim = { 0xb0, 0xa0, 0x88, 0xff };
static const GXColor k_warn = { 0xff, 0x90, 0x70, 0xff };

typedef enum Mode { MODE_NONE, MODE_INTERIOR, MODE_EXTERIOR } Mode;

static bool s_has_cells;
/* pack/extnames.txt, its lines NUL-terminated: from the heap at start-up,
 * kept for the run (a few KB); NULL in packs from before it. */
static char *s_ext_names;
static size_t s_ext_names_size;
static Mode s_mode;
static char s_label[128];      /* the interior's name, or the exterior cell the camera is in */
static char s_interior[256];   /* the interior's pack name */
static bool s_interior_queued; /* false: waiting for the exteriors to unload */
static bool s_place_camera;    /* at the interior's door, or on the ground outside */
static bool s_cell_changed;    /* since the scripts last ran (CellChanged) */
static int s_center_x, s_center_y;
static bool s_center_known;
static int s_stream_timer;
/* The camera's velocity (units a second, smoothed) and the cells being
 * loaded ahead of it, if any: s_ahead_sx and s_ahead_sy are the sides it's
 * heading for (+1 east or north, -1 west or south, 0 neither), s_ahead_x_first whether it
 * meets the east or west one first. */
static f32 s_vel_x, s_vel_y;
static guVector s_last_eye;
static int s_ahead_n;
static int s_ahead_x[AHEAD_MAX], s_ahead_y[AHEAD_MAX];
static int s_ahead_sx, s_ahead_sy;
static bool s_ahead_x_first;
static CellDrawStats s_stats;
static bool s_draw_land = true;
static bool s_draw_objects = true;
static bool s_slot_map = true; /* cell.slot_map: the slots around the camera */
static bool s_hold_camera;     /* scene/perfprobe.h measures a still view */
static bool s_walking = true;  /* false: flying through everything (tcl) */
/* OpenMW's head bobbing ([Camera] head bobbing, ...): on here, where
 * OpenMW has it off, as the maintainer asked. */
static bool s_head_bobbing = true;
static f32 s_bob_step = 90.0f, s_bob_height = 3.0f, s_bob_roll = 0.2f;
static HeadBob s_bob;
/* A door's destination to stand at once the cell is in, instead of the
 * cell's start (or the middle of an exterior). */
static bool s_have_dest;
static guVector s_dest; /* the feet there */
static f32 s_dest_yaw;
/* The door the view faces, for the prompt (copied: its cell may go). */
static bool s_facing_door;
static char s_door_name[64], s_door_label[96];
static bool s_door_locked;
/* Whom it faces, instead: their name, or "" for nobody. */
static char s_facing_name[64];
/* A short message in the middle of the screen ("Locked"). */
static char s_message[SCRIPTVM_TEXT]; /* as long as a script's MessageBox can be */
static f32 s_message_time;
static bool s_message_said;  /* by the game (a script, the journal), not the page */
static bool s_message_drawn; /* in the last frame */

static guVector s_eye;
static f32 s_yaw, s_pitch;

static bool find_interior(const char *text, bool exact_only, char *pack_name, size_t pack_size,
                          char *label, size_t label_size);
static void cmd_coc(int argc, char **argv);
static void cmd_coe(int argc, char **argv);
static bool exterior_exists(int x, int y);
static void cmd_cells(int argc, char **argv);
static void cmd_tcl(int argc, char **argv);
static void cmd_below(int argc, char **argv);
static void cmd_face(int argc, char **argv);
static void forward_vector(guVector *forward, f32 yaw, f32 pitch);

/* The eye over the feet, facing and looking as the view does: the
 * first-person skeleton's head (player.h, scene/eyepoint.h). */
static void eye_over(const guVector *feet)
{
    guVector offset;
    player_eye_offset(s_yaw, s_pitch, &offset);
    s_eye.x = feet->x + offset.x;
    s_eye.y = feet->y + offset.y;
    s_eye.z = feet->z + offset.z;
}

static guVector feet_under_eye(void)
{
    guVector offset;
    player_eye_offset(s_yaw, s_pitch, &offset);
    return (guVector){ s_eye.x - offset.x, s_eye.y - offset.y, s_eye.z - offset.z };
}

/* LoadingScreen::loadingOn, as a place starts loading. With no game yet
 * (the start), a splash. In a game, the frame drawn before the load, without
 * the interface: OpenMW copies the frame before its GUI draws; here the
 * world is drawn once more and copied (ui/loadscreen.h), and the GPU is
 * waited for, as the cells it draws are unloaded next and the loader may
 * reuse their memory. */
static int s_load_peak; /* the most cells and files waiting, this load */

static void begin_loading(void)
{
    bool in_game = s_mode != MODE_NONE;
    if (in_game && !s_place_camera && !loadscreen_active()) {
        cellview_draw_3d();
        loadscreen_capture();
        GX_DrawDone();
    }
    if (!loadscreen_active())
        s_load_peak = 0;
    loadscreen_begin(!in_game);
}

/* Listener::setProgress: OpenMW counts the objects it has put in the
 * scene; here the cells and the models and textures still to read. */
static void report_progress(void)
{
    int waiting = cellslots_pending() + assets_waiting();
    if (waiting > s_load_peak)
        s_load_peak = waiting;
    loadscreen_progress((f32)(s_load_peak - waiting) / (f32)(s_load_peak + 1));
}

/* Where a new game starts (game.start): OpenMW's new game puts the player
 * in the Census and Excise Office, whose way out stays locked until
 * character generation (which Guar doesn't have yet), so by default Guar
 * starts outside in Seyda Neen instead (the maintainer's call, for testing). */
enum { START_OUTSIDE, START_CENSUS_OFFICE, START_COUNT };
static const char *const k_start_names[START_COUNT] = { "seyda_neen", "census_office" };
static const char *const k_start_labels[START_COUNT] = { "Seyda Neen, outside",
                                                         "Census and Excise Office" };
static int s_start = START_OUTSIDE;

static void go_interior(const char *pack_name, const char *label)
{
    begin_loading();
    s_have_dest = false;
    doors_clear();
    s_mode = MODE_INTERIOR;
    snprintf(s_interior, sizeof s_interior, "%s", pack_name);
    snprintf(s_label, sizeof s_label, "%s", label);
    s_interior_queued = false;
    s_place_camera = true;
    s_cell_changed = true;
    strays_put_away(true);
    cellslots_unload_all();
}

static void go_exterior(int x, int y)
{
    begin_loading();
    s_have_dest = false;
    doors_clear();
    strays_put_away(true);
    if (s_mode != MODE_EXTERIOR)
        cellslots_unload_all();
    s_mode = MODE_EXTERIOR;
    /* coe puts you in the middle of the cell, on the ground once it's in. */
    s_yaw = s_pitch = 0.0f;
    guVector feet = { ((f32)x + 0.5f) * CELL_SIZE, ((f32)y + 0.5f) * CELL_SIZE, 0.0f };
    eye_over(&feet);
    s_place_camera = true;
    s_cell_changed = true;
    s_center_known = false;
    s_ahead_n = 0;
    s_vel_x = s_vel_y = 0.0f;
    s_last_eye = s_eye;
}

void cellview_init(void)
{
    settings_add_float("view.distance", &s_view_distance, 1024.0f, 16384.0f,
                       "how far the camera sees, in game units (fog ends there)");
    settings_add_float("view.short_distance", &s_short_distance, 1024.0f, 16384.0f,
                       "how far the camera sees at most near heavy places and snowy regions");
    settings_add_int("view.heavy_triangles", &s_heavy_triangles, 0, 10000000,
                     "a 3x3 with more objects' triangles than this sees view.short_distance");
    settings_add_float("render.viewport", &s_viewport, 0.25f, 1.0f,
                       "share of the screen's width and height the 3D view fills (timing)");
    settings_add_bool("camera.head_bobbing", &s_head_bobbing,
                      "the view dips and rolls a little with each step, walking (OpenMW's)");
    settings_add_float("camera.head_bobbing_step", &s_bob_step, 1.0f, 1000.0f,
                       "head bobbing: units walked in one step");
    settings_add_float("camera.head_bobbing_height", &s_bob_height, 0.0f, 50.0f,
                       "head bobbing: how far the view moves up and down at full speed");
    settings_add_float("camera.head_bobbing_roll", &s_bob_roll, 0.0f, 90.0f,
                       "head bobbing: how far the view rolls at full speed, in degrees");
    settings_add_choice("game.start", &s_start, k_start_names, k_start_labels, START_COUNT,
                        "where Guar starts, from the next start: outside in Seyda Neen, or in "
                        "the Census and Excise Office as OpenMW's new game (its door is locked)");
    settings_add_bool("render.terrain", &s_draw_land, "draw the land");
    settings_add_bool("render.objects", &s_draw_objects, "draw placed objects");
    settings_add_bool("cell.slot_map", &s_slot_map,
                      "show the cells around the camera and their slots' state (cell page)");
    cellslots_init();
    cellpick_init();
    player_init();
    s_ext_names = gamedata_load_text(EXT_NAMES, &s_ext_names_size);
    for (size_t i = 0; s_ext_names && i < s_ext_names_size; i++)
        if (s_ext_names[i] == '\n')
            s_ext_names[i] = '\0';

    console_add_command("coc", "coc \"<name>\"      go to an interior cell", cmd_coc);
    console_add_command("coe", "coe <x> <y>       go to an exterior cell", cmd_coe);
    console_add_command("cells", "cells <text>      list interiors whose names contain text",
                        cmd_cells);
    console_add_command("tcl", "tcl               collision off (fly) or on (walk)", cmd_tcl);
    console_add_command("below", "below             log what collides under you (holes)",
                        cmd_below);
    console_add_command("face", "face              log what the view's middle passes (doors)",
                        cmd_face);

    s_has_cells = pack_is_open() && pack_find(CELLS_LIST) != NULL;
    if (!s_has_cells) {
        log_info("cell", "no cells in the pack: build it again with guarconv pack build");
        return;
    }
}

void cellview_start(void)
{
    if (!s_has_cells)
        return;
    if (s_start == START_OUTSIDE && exterior_exists(START_X, START_Y)) {
        go_exterior(START_X, START_Y);
        return;
    }
    /* OpenMW's start, or else the first interior in the list. */
    char pack_name[256], label[128];
    if (find_interior(DEFAULT_CELL, false, pack_name, sizeof pack_name, label, sizeof label) ||
        find_interior("", false, pack_name, sizeof pack_name, label, sizeof label))
        go_interior(pack_name, label);
}

bool cellview_has_cells(void)
{
    return s_has_cells;
}

const Arena *cellview_arena(void)
{
    return cellslots_summary();
}

/* Finds an interior in pack/cells.txt: the one named exactly (ignoring
 * case), or else (unless exact_only) the first whose name contains the
 * text. Lines are "int|ext <tab> pack name <tab> name". */
static bool find_interior(const char *text, bool exact_only, char *pack_name, size_t pack_size,
                          char *label, size_t label_size)
{
    char *list = gamedata_load_text(CELLS_LIST, NULL);
    if (!list)
        return false;
    bool found = false;
    size_t text_len = strlen(text);
    for (int exact = 1; exact >= (exact_only ? 1 : 0) && !found; exact--) {
        for (char *line = list; line && *line && !found;) {
            char *next = strchr(line, '\n');
            if (next)
                *next = '\0';
            char *tab1 = strchr(line, '\t');
            char *tab2 = tab1 ? strchr(tab1 + 1, '\t') : NULL;
            if (tab1 && tab2 && strncmp(line, "int", 3) == 0) {
                const char *name = tab2 + 1;
                bool match = exact ? strcasecmp(name, text) == 0 : false;
                for (const char *p = name; !exact && !match && *p; p++)
                    match = strncasecmp(p, text, text_len) == 0;
                if (match) {
                    snprintf(pack_name, pack_size, "%.*s", (int)(tab2 - tab1 - 1), tab1 + 1);
                    snprintf(label, label_size, "%s", name);
                    found = true;
                }
            }
            if (next)
                *next = '\n';
            line = next ? next + 1 : NULL;
        }
    }
    free(list);
    return found;
}

static void cmd_coc(int argc, char **argv)
{
    if (argc < 2) {
        console_print("coc \"<cell name>\", e.g. coc \"Seyda Neen, Census and Excise Office\"");
        return;
    }
    /* Words without quotes count too: coc seyda neen, census */
    char text[128] = "";
    for (int i = 1; i < argc; i++) {
        size_t len = strlen(text);
        snprintf(text + len, sizeof text - len, "%s%s", i > 1 ? " " : "", argv[i]);
    }
    char pack_name[256], label[128];
    if (!find_interior(text, false, pack_name, sizeof pack_name, label, sizeof label)) {
        console_printf("no interior cell named \"%s\" in the pack (try cells %s)", text, text);
        return;
    }
    go_interior(pack_name, label);
    console_printf("going to %s", label);
}

/* Whether the pack has anything for exterior (x, y): land or objects. */
static bool exterior_exists(int x, int y)
{
    char name[64];
    snprintf(name, sizeof name, "terrain/%d,%d.gtr", x, y);
    if (pack_find(name))
        return true;
    snprintf(name, sizeof name, "cells/ext/%d,%d.gcl", x, y);
    return pack_find(name) != NULL;
}

static void cmd_coe(int argc, char **argv)
{
    if (argc < 3) {
        console_print("coe <x> <y>, e.g. coe -2 -9 (Seyda Neen)");
        return;
    }
    int x = atoi(argv[1]), y = atoi(argv[2]);
    if (!exterior_exists(x, y)) {
        console_printf("exterior %d, %d has no land or objects in the pack", x, y);
        return;
    }
    go_exterior(x, y);
    console_printf("going to exterior %d, %d", x, y);
}

static void cmd_cells(int argc, char **argv)
{
    const char *text = argc > 1 ? argv[1] : "";
    char *list = gamedata_load_text(CELLS_LIST, NULL);
    if (!list) {
        console_print("no cells in the pack");
        return;
    }
    int shown = 0, total = 0;
    for (char *line = strtok(list, "\n"); line; line = strtok(NULL, "\n")) {
        char *tab2 = strchr(line, '\t') ? strchr(strchr(line, '\t') + 1, '\t') : NULL;
        if (!tab2 || strncmp(line, "int", 3) != 0)
            continue;
        const char *name = tab2 + 1;
        bool match = !*text;
        for (const char *p = name; !match && *p; p++)
            match = strncasecmp(p, text, strlen(text)) == 0;
        if (!match)
            continue;
        if (shown < 20) {
            console_print(name);
            shown++;
        }
        total++;
    }
    free(list);
    if (total > shown)
        console_printf("...and %d more", total - shown);
    else if (total == 0)
        console_printf("no interior's name contains \"%s\"", text);
}

CellSlot *cellview_shown_interior(void)
{
    CellSlot *s = cellslots_slot(CELLSLOTS_SLOTS);
    return s_mode == MODE_INTERIOR && s->state == SLOT_SHOWN ? s : NULL;
}

/* How far a point is outside cell (cx, cy), along x or y, whichever is more. */
static f32 outside_cell(int cx, int cy, f32 x, f32 y)
{
    f32 dx = fmaxf((f32)cx * CELL_SIZE - x, x - (f32)(cx + 1) * CELL_SIZE);
    f32 dy = fmaxf((f32)cy * CELL_SIZE - y, y - (f32)(cy + 1) * CELL_SIZE);
    return fmaxf(fmaxf(dx, dy), 0.0f);
}

/* Whether a slot is in the 3x3 around the camera (an interior counts): the
 * row loaded ahead is past the view distance, so it isn't drawn. */
static bool in_3x3(const CellSlot *s)
{
    return s->interior || (abs(s->x - s_center_x) <= 1 && abs(s->y - s_center_y) <= 1);
}

static bool in_ahead(int x, int y)
{
    for (int i = 0; i < s_ahead_n; i++)
        if (s_ahead_x[i] == x && s_ahead_y[i] == y)
            return true;
    return false;
}

static void add_ahead(int x, int y)
{
    if (s_ahead_n < AHEAD_MAX) {
        s_ahead_x[s_ahead_n] = x;
        s_ahead_y[s_ahead_n] = y;
        s_ahead_n++;
    }
}

/* How long until the camera, at its velocity along one axis, is far enough
 * past the side of its cell c it's heading for to move the 3x3 on, and
 * which side (*side: +1 or -1); negative while it's still along the axis. */
static f32 time_to_side(f32 eye, f32 vel, int c, int *side)
{
    if (fabsf(vel) <= PRELOAD_MIN_SPEED)
        return -1.0f;
    *side = vel > 0.0f ? 1 : -1;
    f32 edge =
        vel > 0.0f ? (f32)(c + 1) * CELL_SIZE + BORDER_MARGIN : (f32)c * CELL_SIZE - BORDER_MARGIN;
    return fmaxf((edge - eye) / vel, 0.0f);
}

static const char *side_name(int sx, int sy)
{
    return sx > 0 ? "east" : sx < 0 ? "west" : sy > 0 ? "north" : "south";
}

/* Picks the cells to load ahead from the camera's velocity (see
 * PRELOAD_LEAD). What's chosen stays until something else is, or the 3x3
 * moves, so stopping for a moment doesn't throw it away. */
static void choose_ahead(int cx, int cy)
{
    f32 lead = PRELOAD_LEAD * 3.0f * cellslots_load_ms() / 1000.0f + PRELOAD_SLACK;
    int sx = 0, sy = 0;
    f32 tx = time_to_side(s_eye.x, s_vel_x, cx, &sx);
    f32 ty = time_to_side(s_eye.y, s_vel_y, cy, &sy);
    f32 keep = lead * PRELOAD_KEEP;
    bool x_soon = tx >= 0.0f && tx < (s_ahead_n && sx == s_ahead_sx ? keep : lead);
    bool y_soon = ty >= 0.0f && ty < (s_ahead_n && sy == s_ahead_sy ? keep : lead);
    if (!x_soon && !y_soon)
        return;
    if (!x_soon)
        sx = 0;
    if (!y_soon)
        sy = 0;
    bool x_first = x_soon && (!y_soon || tx <= ty);
    if (x_soon && y_soon && s_ahead_n && s_ahead_sx == sx && s_ahead_sy == sy &&
        fabsf(tx - ty) < PRELOAD_SWITCH)
        x_first = s_ahead_x_first; /* about the same: keep the order */
    if (s_ahead_n && s_ahead_sx == sx && s_ahead_sy == sy && s_ahead_x_first == x_first)
        return; /* already these */

    s_ahead_sx = sx;
    s_ahead_sy = sy;
    s_ahead_x_first = x_first;
    s_ahead_n = 0;
    int ax = cx + 2 * sx, ay = cy + 2 * sy;
    for (int i = -1; i <= 1; i++) {
        if (x_first)
            add_ahead(ax, cy + i);
        else
            add_ahead(cx + i, ay);
    }
    if (sx && sy) {
        add_ahead(ax, ay);
        if (x_first) {
            add_ahead(cx + sx, ay);
            add_ahead(cx, ay);
        } else {
            add_ahead(ax, cy + sy);
            add_ahead(ax, cy);
        }
    }
    int exist = 0;
    for (int i = 0; i < s_ahead_n; i++)
        exist += exterior_exists(s_ahead_x[i], s_ahead_y[i]);
    if (!exist)
        return;
    f32 first = x_first ? tx : ty;
    if (sx && sy)
        log_info("cell", "loading ahead: %s in about %.1f s, then %s in %.1f s",
                 x_first ? side_name(sx, 0) : side_name(0, sy), first,
                 x_first ? side_name(0, sy) : side_name(sx, 0), x_first ? ty : tx);
    else
        log_info("cell", "loading ahead: %s in about %.1f s", side_name(sx, sy), first);
}

/* Frees slots for `wanted` more cells: cells loaded ahead for a way the
 * camera didn't go stay while their slots aren't needed (it may turn back),
 * then give them up, the farthest from the camera first. */
static void make_room(int wanted)
{
    int free_slots = 0; /* or free once the loader lets go */
    for (int i = 0; i < CELLSLOTS_CELLS; i++) {
        const CellSlot *s = cellslots_slot(i);
        free_slots +=
            !s->interior && (s->state == SLOT_FREE || (s->state == SLOT_LOADING && s->cancel));
    }
    for (int need = wanted - free_slots; need > 0; need--) {
        CellSlot *farthest = NULL;
        f32 far_d = -1.0f;
        for (int i = 0; i < CELLSLOTS_CELLS; i++) {
            CellSlot *s = cellslots_slot(i);
            if (s->interior || s->state == SLOT_FREE || s->cancel || in_3x3(s) ||
                in_ahead(s->x, s->y))
                continue;
            f32 dx = ((f32)s->x + 0.5f) * CELL_SIZE - s_eye.x;
            f32 dy = ((f32)s->y + 0.5f) * CELL_SIZE - s_eye.y;
            f32 d = dx * dx + dy * dy;
            if (d > far_d) {
                far_d = d;
                farthest = s;
            }
        }
        if (!farthest)
            return;
        cellslots_unload(farthest); /* free now, or once the loader lets go */
    }
}

/* When the 3x3 moves on: how many of the cells it takes in were already
 * loaded (by loading ahead), so the log shows whether that keeps up. */
static void log_crossing(int old_x, int old_y, int cx, int cy)
{
    int new_cells = 0, ready = 0;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++) {
            int x = cx + dx, y = cy + dy;
            if ((abs(x - old_x) <= 1 && abs(y - old_y) <= 1) || !exterior_exists(x, y))
                continue;
            new_cells++;
            const CellSlot *s = cellslots_find_exterior(x, y);
            ready += s && s->state == SLOT_SHOWN;
        }
    if (abs(cx - old_x) <= 1 && abs(cy - old_y) <= 1 && new_cells)
        log_info("cell", "into %d, %d: %d of %d new cells already loaded", cx, cy, ready,
                 new_cells);
}

/* Outside: keeps the 3x3 around the camera loaded, the middle first, and
 * the row ahead after it. */
static void stream_exteriors(void)
{
    int cx = (int)floorf(s_eye.x / CELL_SIZE), cy = (int)floorf(s_eye.y / CELL_SIZE);
    /* Named as OpenMW names the player's cell: where the player is (the
     * feet, walking; the camera, flying), even before the 3x3 moves. */
    guVector at = s_walking ? feet_under_eye() : s_eye;
    snprintf(s_label, sizeof s_label, "Exterior %d, %d", (int)floorf(at.x / CELL_SIZE),
             (int)floorf(at.y / CELL_SIZE));
    if (s_center_known && (cx != s_center_x || cy != s_center_y) &&
        outside_cell(s_center_x, s_center_y, s_eye.x, s_eye.y) < BORDER_MARGIN) {
        cx = s_center_x; /* not far enough past the border yet */
        cy = s_center_y;
    }
    bool moved = !s_center_known || cx != s_center_x || cy != s_center_y;
    /* Behind the loading screen, a slot that comes free is used at once. */
    if (!moved && --s_stream_timer > 0 && !s_place_camera)
        return;
    s_stream_timer = STREAM_EVERY;
    if (moved && s_center_known) {
        log_crossing(s_center_x, s_center_y, cx, cy);
        s_cell_changed = true; /* OpenMW's changeCellGrid */
    }
    s_center_x = cx;
    s_center_y = cy;
    s_center_known = true;
    if (moved)
        s_ahead_n = 0; /* chosen for the old 3x3 */
    choose_ahead(cx, cy);

    /* Unload an interior and what's left the 5x5 around the camera. */
    for (int i = 0; i < CELLSLOTS_CELLS; i++) {
        CellSlot *s = cellslots_slot(i);
        if (s->state != SLOT_FREE && (s->interior || abs(s->x - cx) > 2 || abs(s->y - cy) > 2))
            cellslots_unload(s);
    }
    /* The middle, then the four sides, then the corners, then the cells
     * ahead, in the order they'll be needed. */
    static const int k_order[9][2] = { { 0, 0 }, { 0, 1 },  { 1, 0 },   { 0, -1 }, { -1, 0 },
                                       { 1, 1 }, { 1, -1 }, { -1, -1 }, { -1, 1 } };
    int wanted = 0;
    for (int pass = 0; pass < 2; pass++) {
        for (int k = 0; k < 9 + s_ahead_n; k++) {
            int x = k < 9 ? cx + k_order[k][0] : s_ahead_x[k - 9];
            int y = k < 9 ? cy + k_order[k][1] : s_ahead_y[k - 9];
            CellSlot *s = cellslots_find_exterior(x, y);
            if (pass == 0)
                wanted += !s && exterior_exists(x, y);
            else if (s)
                cellslots_keep(s); /* wanted again before it finished loading */
            else if (exterior_exists(x, y))
                cellslots_queue_exterior(x, y, k == 0 ? 0 : k < 5 ? 1 : k < 9 ? 2 : 3);
        }
        if (pass == 0)
            make_room(wanted);
    }
}

/* Stands the walking player under the camera (just above the ground it
 * was placed on, so they settle onto it). */
static void place_player(bool settle)
{
    guVector feet = feet_under_eye();
    feet.z += settle ? 0.0f : 1.0f;
    player_place(&feet, settle);
}

/* A place is in: its creatures onto the ground while the loading screen
 * still covers it, then the player. */
static void arrive(void)
{
    guVector feet = feet_under_eye();
    actorsettle_arrive(&feet);
    s_place_camera = false;
    actors_update(&feet, 0.0f); /* alive before they're first seen */
    s_have_dest = false;
    loadscreen_end();
    place_player(true);
}

/* Whether every cell of the 3x3 that exists is in, as OpenMW loads the whole
 * grid behind its loading screen (Scene::changeCellGrid): with only the
 * middle in, the cells round it came into view one by one. */
static bool grid_shown(void)
{
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (!cellview_shows_exterior(s_center_x + dx, s_center_y + dy))
                return false;
    return true;
}

static void place_camera(void)
{
    if (s_mode == MODE_INTERIOR) {
        CellSlot *in = cellview_shown_interior();
        if (!in || !strays_ready())
            return;
        if (s_have_dest) {
            s_yaw = s_dest_yaw;
            s_pitch = 0.0f;
            eye_over(&s_dest);
        } else if (in->cell_ok) {
            guVector feet;
            cell_start(&in->cell, &feet, &s_yaw);
            s_pitch = 0.0f;
            eye_over(&feet);
        }
        arrive();
        return;
    }
    if (!s_center_known || !grid_shown() || !strays_ready())
        return;
    /* The land under the feet: the eye is a few units from them, so near a
     * border it can be over the next cell. */
    guVector feet = feet_under_eye();
    CellSlot *under =
        cellslots_find_exterior((int)floorf(feet.x / CELL_SIZE), (int)floorf(feet.y / CELL_SIZE));
    if (under && under->state != SLOT_SHOWN)
        return; /* its land isn't in yet */
    f32 ground;
    bool on_land =
        under && under->terrain_ok && terrain_height(&under->terrain, feet.x, feet.y, &ground);
    /* A door's destination: OpenMW puts it no lower than the land, then
     * traces it down (place_player). coe: on the land. */
    if (on_land && (!s_have_dest || feet.z < ground))
        feet.z = ground;
    eye_over(&feet);
    arrive();
}

static void show_message(const char *text)
{
    snprintf(s_message, sizeof s_message, "%s", text);
    s_message_time = 2.0f;
    s_message_said = false;
}

void cellview_show_message(const char *text, float seconds)
{
    snprintf(s_message, sizeof s_message, "%s", text);
    s_message_time = seconds;
    s_message_said = true;
}

const char *cellview_take_message(void)
{
    if (s_message_time <= 0.0f || !s_message_said)
        return NULL;
    s_message_time = 0.0f;
    return s_message;
}

/* Goes to dest (the feet) facing yaw, as OpenMW's teleports (doors,
 * scripts): into the interior pack_name (label: its name), or outside
 * (pack_name NULL: the exterior dest is in, which must exist). An
 * exterior already shown is only walked into, as OpenMW's changePlayerCell. */
static void go_to(const char *pack_name, const char *label, const guVector *dest, f32 yaw)
{
    if (!pack_name) {
        int x = (int)floorf(dest->x / CELL_SIZE), y = (int)floorf(dest->y / CELL_SIZE);
        CellSlot *there = s_mode == MODE_EXTERIOR ? cellslots_find_exterior(x, y) : NULL;
        if (there && there->state == SLOT_SHOWN && !s_place_camera) {
            s_yaw = yaw;
            eye_over(dest);
            s_last_eye = s_eye; /* a jump, not a speed to load ahead for */
            place_player(true);
            return;
        }
        go_exterior(x, y);
        s_yaw = yaw;
        eye_over(dest);
        s_last_eye = s_eye;
    } else if (cellview_shown_interior() && strcmp(pack_name, s_interior) == 0) {
        /* Within the same cell: only moved. */
        s_yaw = yaw;
        s_pitch = 0.0f;
        eye_over(dest);
        place_player(true);
        return;
    } else {
        go_interior(pack_name, label);
    }
    s_have_dest = true;
    s_dest = *dest;
    s_dest_yaw = yaw;
}

/* Goes through a door, as OpenMW's ActionTeleport: to its destination
 * cell, standing where it says, facing its way. */
static void use_door(const Cell *c, const GclDoor *door)
{
    if (door->flags & GCL_DOOR_LOCKED) {
        show_message("Locked"); /* OpenMW plays the locked sound; no keys or picks yet */
        return;
    }
    /* Copied first: going elsewhere unloads this cell. */
    guVector dest = { door->position[0], door->position[1], door->position[2] };
    f32 yaw = door->rotation[2];
    char interior[128], label[128];
    snprintf(interior, sizeof interior, "%s", cell_string(c, door->interior));
    snprintf(label, sizeof label, "%s", cell_string(c, door->label));
    log_info("door", "to %s, at %.0f %.0f %.0f", label, dest.x, dest.y, dest.z);
    if (door->flags & GCL_DOOR_EXTERIOR) {
        int x = (int)floorf(dest.x / CELL_SIZE), y = (int)floorf(dest.y / CELL_SIZE);
        if (!exterior_exists(x, y)) {
            /* Nothing there would ever load: the loading screen would stay. */
            show_message("That place isn't in the pack");
            log_warn("door", "exterior %d, %d has no land or objects in the pack", x, y);
            return;
        }
        strays_follow(NULL, &dest);
        go_to(NULL, NULL, &dest, yaw);
    } else {
        char pack_name[256], found[128];
        /* The exact name only: the nearest match could be another place. */
        if (!find_interior(interior, true, pack_name, sizeof pack_name, found, sizeof found)) {
            show_message("That place isn't in the pack");
            log_warn("door", "%s isn't in pack/cells.txt", interior);
            return;
        }
        strays_follow(found, &dest);
        go_to(pack_name, found, &dest, yaw);
    }
}

/* A script's teleport, done once the frame's scripts have run (going
 * elsewhere unloads the cells they run in). */
static struct {
    bool pending;
    bool interior;
    bool has_feet; /* else where the interior starts (cell_start) */
    char pack_name[256], label[128];
    guVector feet;
    f32 yaw;
} s_teleport;

bool cellview_has_interior(const char *name)
{
    char pack_name[256], label[128];
    return find_interior(name, true, pack_name, sizeof pack_name, label, sizeof label);
}

bool cellview_teleport(const char *interior, const guVector *feet, f32 yaw)
{
    /* Checked before anything is stored, so a failed call leaves a
     * teleport already pending this frame as it was. */
    char pack_name[sizeof s_teleport.pack_name], label[sizeof s_teleport.label];
    if (interior &&
        !find_interior(interior, true, pack_name, sizeof pack_name, label, sizeof label))
        return false;
    if (!interior && !feet)
        return false;
    if (!interior &&
        !exterior_exists((int)floorf(feet->x / CELL_SIZE), (int)floorf(feet->y / CELL_SIZE))) {
        log_warn("cell", "a script sent the player to %.0f %.0f: no exterior there in the pack",
                 feet->x, feet->y);
        return false;
    }
    s_teleport.interior = interior != NULL;
    if (interior) {
        memcpy(s_teleport.pack_name, pack_name, sizeof pack_name);
        memcpy(s_teleport.label, label, sizeof label);
    }
    s_teleport.has_feet = feet != NULL;
    if (feet)
        s_teleport.feet = *feet;
    s_teleport.yaw = yaw;
    s_teleport.pending = true;
    return true;
}

static void teleport_now(void)
{
    if (!s_teleport.pending)
        return;
    s_teleport.pending = false;
    if (!s_teleport.has_feet) { /* COC: where the interior starts, as coc does */
        log_info("cell", "a script moves the player to %s", s_teleport.label);
        go_interior(s_teleport.pack_name, s_teleport.label);
        return;
    }
    log_info("cell", "a script moves the player to %s, at %.0f %.0f %.0f",
             s_teleport.interior ? s_teleport.label : "outside", s_teleport.feet.x,
             s_teleport.feet.y, s_teleport.feet.z);
    go_to(s_teleport.interior ? s_teleport.pack_name : NULL, s_teleport.label, &s_teleport.feet,
          s_teleport.yaw);
}

void cellview_move_player(const guVector *feet)
{
    if (s_mode == MODE_EXTERIOR) {
        CellSlot *there = cellslots_find_exterior((int)floorf(feet->x / CELL_SIZE),
                                                  (int)floorf(feet->y / CELL_SIZE));
        if (!there || there->state != SLOT_SHOWN) {
            /* Nothing to stand on there yet: as a teleport, waiting for it */
            cellview_teleport(NULL, feet, s_yaw);
            return;
        }
    }
    eye_over(feet);
    if (s_walking)
        player_place(feet, false);
}

bool cellview_land_height(f32 x, f32 y, f32 *height)
{
    CellSlot *s = cellslots_find_exterior((int)floorf(x / CELL_SIZE), (int)floorf(y / CELL_SIZE));
    return s && s->state == SLOT_SHOWN && s->terrain_ok &&
           terrain_height(&s->terrain, x, y, height);
}

void cellview_turn_player(f32 pitch, f32 yaw)
{
    s_pitch = fmaxf(-MAX_PITCH, fminf(pitch, MAX_PITCH));
    s_yaw = yaw;
    guVector feet = feet_under_eye();
    eye_over(&feet); /* the eye turns about the neck */
}

/* Someone the view faces: their name shows, as OpenMW's tooltip has it, and A
 * talks to them (Npc::activate, Creature::activate). */
static void face_someone(const Cell *c, u32 ref, int actor)
{
    snprintf(s_facing_name, sizeof s_facing_name, "%s", cell_actor_name(c, actor));
    ScriptTarget who;
    const WorldRef id = { c->ref_ids[ref].number, c->ref_ids[ref].file };
    if (input_pressed(ACTION_ACTIVATE) && localscripts_find_ref(id, &who))
        talking_to(&who);
}

/* What the view faces, for the prompt; A uses a door, or talks to someone. */
static void update_facing(void)
{
    s_facing_door = false;
    s_facing_name[0] = '\0';
    if (!s_walking || console_is_open()) /* no prompt over the console */
        return;
    guVector forward;
    forward_vector(&forward, s_yaw, s_pitch);
    Faced f;
    if (!facing_find(&s_eye, &forward, FACING_REACH, &f))
        return;
    const int actor = cell_actor(&f.slot->cell, f.ref);
    if (actor >= 0) {
        face_someone(&f.slot->cell, f.ref, actor);
        return;
    }
    const GclDoor *door = cell_door(&f.slot->cell, f.ref);
    if (!door)
        return;
    s_facing_door = true;
    snprintf(s_door_name, sizeof s_door_name, "%s", cell_string(&f.slot->cell, door->name));
    snprintf(s_door_label, sizeof s_door_label, "%s", cell_string(&f.slot->cell, door->label));
    s_door_locked = door->flags & GCL_DOOR_LOCKED;
    if (!input_pressed(ACTION_ACTIVATE))
        return;
    if (!(door->flags & GCL_DOOR_SWINGS))
        use_door(&f.slot->cell, door);
    else if (s_door_locked)
        show_message("Locked");
    else
        doors_use(f.slot, f.ref);
}

bool cellview_toggle_collision(void)
{
    s_walking = !s_walking;
    if (s_walking)
        place_player(false);
    return s_walking;
}

static void cmd_tcl(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    console_print(cellview_toggle_collision() ? "Collision on: walking" : "Collision off: flying");
}

/* Logs what collides under the feet (or the camera, flying), for finding
 * holes in the floor: fly over one with tcl, then below. */
static void cmd_below(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    guVector at = s_walking ? feet_under_eye() : s_eye;
    int found = player_log_below(&at);
    console_printf("%d things collide under %.0f %.0f %.0f: listed in the log", found, at.x, at.y,
                   at.z);
}

/* Logs everything the line from the eye through the middle of the view
 * passes within 400 units, for finding why a door can't be used. */
static void cmd_face(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    guVector forward;
    forward_vector(&forward, s_yaw, s_pitch);
    f32 from[3] = { s_eye.x, s_eye.y, s_eye.z }, dir[3] = { forward.x, forward.y, forward.z };
    log_info("face", "from %.0f %.0f %.0f toward %.2f %.2f %.2f (reach %.0f):", s_eye.x, s_eye.y,
             s_eye.z, forward.x, forward.y, forward.z, FACING_REACH);
    int found = 0;
    for (int i = 0; i < cellslots_count(); i++) {
        CellSlot *s = cellslots_slot(i);
        if (s->state == SLOT_SHOWN && s->cell_ok)
            found += cell_log_ray(&s->cell, from, dir, 400.0f);
    }
    Faced f;
    if (facing_find(&s_eye, &forward, FACING_REACH, &f))
        log_info("face", "faced: object %u at %.0f%s", (unsigned)f.ref, f.distance,
                 cell_door(&f.slot->cell, f.ref) ? " (a door)" : "");
    else
        log_info("face", "faced: nothing within reach (or the land is nearer)");
    console_printf("%d objects along the view: listed in the log", found);
}

/* Eases toward the short view distance while the 3x3 is heavy or a snowy
 * cell is in it (a coast next to Solstheim's snow counts too), or switches
 * at once while the camera waits to be placed (after coe). */
static u32 shown_triangles(bool *snowy)
{
    u32 triangles = 0;
    for (int i = 0; s_mode == MODE_EXTERIOR && i < cellslots_count(); i++) {
        CellSlot *s = cellslots_slot(i);
        if (s->state != SLOT_SHOWN || !s->cell_ok || !in_3x3(s))
            continue;
        triangles += cell_triangles(&s->cell);
        *snowy |= cell_snowy(&s->cell);
    }
    return triangles;
}

u32 cellview_3x3_triangles(void)
{
    bool snowy = false;
    return shown_triangles(&snowy);
}

static void update_short_view(f32 dt)
{
    bool snowy = false;
    u32 triangles = shown_triangles(&snowy);
    bool heavy = triangles > (u32)s_heavy_triangles;
    f32 target = heavy || snowy ? 1.0f : 0.0f;
    static f32 s_last_target;
    if (target != s_last_target) {
        if (target > 0.0f)
            log_info("view", "%s (%u triangles in the 3x3): seeing %.0f",
                     heavy ? "a heavy place" : "a snowy region", (unsigned)triangles,
                     fminf(s_view_distance, s_short_distance));
        else
            log_info("view", "nothing heavy or snowy near (%u triangles): seeing %.0f",
                     (unsigned)triangles, s_view_distance);
        s_last_target = target;
    }
    if (s_place_camera) {
        s_short = target;
        return;
    }
    f32 step = dt / SHORT_FADE_SECONDS;
    s_short = target > s_short ? fminf(s_short + step, target) : fmaxf(s_short - step, target);
}

/* How far the camera sees now. */
static f32 view_distance(void)
{
    if (s_mode != MODE_EXTERIOR)
        return s_view_distance;
    f32 near = fminf(s_view_distance, s_short_distance);
    return s_view_distance + (near - s_view_distance) * s_short;
}

static void forward_vector(guVector *forward, f32 yaw, f32 pitch)
{
    /* Yaw 0 looks along +Y (north) and turns clockwise, as Morrowind's does. */
    forward->x = sinf(yaw) * cosf(pitch);
    forward->y = cosf(yaw) * cosf(pitch);
    forward->z = sinf(pitch);
}

/* The camera's velocity from last frame's move, smoothed over a few frames. */
static void track_velocity(f32 dt)
{
    if (dt > 0.0f) {
        s_vel_x += ((s_eye.x - s_last_eye.x) / dt - s_vel_x) * 0.2f;
        s_vel_y += ((s_eye.y - s_last_eye.y) / dt - s_vel_y) * 0.2f;
    }
    s_last_eye = s_eye;
}

void cellview_update(void)
{
    teleport_now();
    track_velocity(video_elapsed_seconds());
    cellslots_update();
    hitch_mark("cell slots");
    for (int i = 0; i < cellslots_count(); i++) {
        CellSlot *s = cellslots_slot(i);
        if (s->state == SLOT_SHOWN && s->cell_ok)
            cell_apply_world_state(&s->cell, &s->arena);
    }
    hitch_mark("world state");
    if (s_mode == MODE_INTERIOR && !s_interior_queued)
        s_interior_queued = cellslots_queue_interior(s_interior, s_label);
    if (s_mode == MODE_EXTERIOR)
        stream_exteriors();
    strays_update();
    hitch_mark("streaming");
    if (s_place_camera) {
        report_progress();
        place_camera();
    }
    f32 dt = video_elapsed_seconds();
    s_message_time = fmaxf(0.0f, s_message_time - dt);
    s_message_drawn = false;
    /* A message box with buttons, or a talk, is a window (OpenMW's
     * isGuiMode): the world waits while it's open, doors and the player too
     * (World::update and updatePhysics, paused). Cells still load. */
    bool window = guimode_window();
    doors_update(window ? 0.0f : dt, s_walking);
    hitch_mark("doors");
    if (!window && s_mode != MODE_NONE && !s_place_camera) {
        guVector player = feet_under_eye();
        actorsettle_update(&player); /* creatures onto the ground, as OpenMW's Actors::update */
        hitch_mark("settling");
        /* All stand still for perf, and while the console is open, as game
         * time does (OpenMW's DateTimeManager::updateIsPaused). */
        bool still = s_hold_camera || console_is_open();
        actors_update(&player, still ? 0.0f : fminf(dt, 0.2f));
    }
    hitch_mark("actors");
    s_facing_door = false;
    s_facing_name[0] = '\0';
    update_short_view(dt);
    if (s_mode == MODE_NONE || s_hold_camera || window)
        return;

    s_yaw += input_look_x() * TURN_SPEED * dt;
    s_pitch += input_look_y() * TURN_SPEED * dt;
    if (s_pitch > MAX_PITCH)
        s_pitch = MAX_PITCH;
    if (s_pitch < -MAX_PITCH)
        s_pitch = -MAX_PITCH;

    /* The stick, or the D-pad for a Wii Remote on its own. */
    f32 forward_amount =
        input_move_y() + (f32)(input_held(ACTION_UI_UP) - input_held(ACTION_UI_DOWN));
    f32 side_amount =
        input_move_x() + (f32)(input_held(ACTION_UI_RIGHT) - input_held(ACTION_UI_LEFT));
    if (s_walking) {
        if (s_place_camera)
            return; /* stands once the cell is in */
        guVector feet;
        player_walk(fmaxf(-1.0f, fminf(forward_amount, 1.0f)),
                    fmaxf(-1.0f, fminf(side_amount, 1.0f)), s_yaw, dt, input_pressed(ACTION_JUMP),
                    &feet);
        eye_over(&feet);
        headbob_update(&s_bob, player_speed(), player_on_ground(), s_head_bobbing, dt, s_bob_step,
                       s_bob_height, s_bob_roll);
        if (player_fell_away()) {
            s_walking = false;
            console_print("Fell with nothing to land on: back where you were, flying (tcl walks)");
        }
        update_facing();
        return;
    }
    headbob_update(&s_bob, 0.0f, false, s_head_bobbing, dt, s_bob_step, s_bob_height, s_bob_roll);
    f32 up_amount = (f32)(input_held(ACTION_TAB_NEXT) - input_held(ACTION_TAB_PREV));
    f32 speed = MOVE_SPEED * dt * (input_held(ACTION_ACTIVATE) ? FAST_FACTOR : 1.0f);

    guVector forward;
    forward_vector(&forward, s_yaw, s_pitch);
    guVector right = { cosf(s_yaw), -sinf(s_yaw), 0.0f };
    s_eye.x += (forward.x * forward_amount + right.x * side_amount) * speed;
    s_eye.y += (forward.y * forward_amount + right.y * side_amount) * speed;
    s_eye.z += (forward.z * forward_amount + up_amount) * speed;
}

/* The biggest bounding sphere among the shown cells' objects and land. */
static f32 shown_max_radius(void)
{
    f32 radius = 0.0f;
    for (int i = 0; i < cellslots_count(); i++) {
        const CellSlot *s = cellslots_slot(i);
        if (s->state != SLOT_SHOWN || !in_3x3(s))
            continue;
        if (s->cell_ok && s->cell.max_radius > radius)
            radius = s->cell.max_radius;
        if (s->terrain_ok && s->terrain.max_radius > radius)
            radius = s->terrain.max_radius;
    }
    return radius;
}

/* The view from eye along forward. guLookAt() wants a point to look at,
 * and eye + forward rounds forward's small parts away far from the world's
 * origin (y -72,000 in Seyda Neen: steps of 1/128): looking straight down,
 * where forward's sideways part is 0.07, the heading jumped by up to 2.8
 * degrees a frame as the view turned. So the rotation comes from forward
 * alone, looked at from the origin, and the eye moves it after. */
static void view_matrix(Mtx view, const guVector *eye, const guVector *forward, f32 roll)
{
    guVector origin = { 0.0f, 0.0f, 0.0f }, up = { 0.0f, 0.0f, 1.0f };
    if (roll != 0.0f && fabsf(forward->x) + fabsf(forward->y) > 1e-3f) {
        /* Rolled about forward: up turns toward the right. */
        guVector right = { forward->y, -forward->x, 0.0f }, level;
        guVecNormalize(&right);
        guVecCross(&right, forward, &level);
        up.x = level.x * cosf(roll) + right.x * sinf(roll);
        up.y = level.y * cosf(roll) + right.y * sinf(roll);
        up.z = level.z * cosf(roll) + right.z * sinf(roll);
    }
    guLookAt(view, &origin, &up, forward);
    for (int i = 0; i < 3; i++)
        view[i][3] = -(view[i][0] * eye->x + view[i][1] * eye->y + view[i][2] * eye->z);
}

void cellview_draw_3d(void)
{
    if (s_mode == MODE_NONE || s_place_camera)
        return; /* loading: the loading screen (ui/loadscreen.h) */
    guVector forward;
    forward_vector(&forward, s_yaw, s_pitch);
    Mtx view;
    guVector eye = s_eye; /* where the view is: bobbing with the steps */
    eye.z += s_bob.offset;
    view_matrix(view, &eye, &forward, s_bob.roll);

    f32 distance = view_distance();
    f32 aspect = video_is_widescreen() ? 16.0f / 9.0f : 4.0f / 3.0f;
    Mtx44 projection;
    f32 clip_far = distance + 2.0f * shown_max_radius() + FAR_SLACK;
    guPerspective(projection, FIELD_OF_VIEW, aspect, NEAR_PLANE, clip_far);
    Frustum frustum;
    frustum.tan_half_y = tanf(FIELD_OF_VIEW * 0.5f * (f32)M_PI / 180.0f);
    frustum.tan_half_x = frustum.tan_half_y * aspect;
    frustum.near = NEAR_PLANE;
    frustum.far = distance;
    frustum.clip_far = clip_far;

    /* Interiors: OpenMW's fog without distant land, from view distance x
     * (1 - the cell's fog density) to the view distance; no fog at density
     * 0. The background is the fog color, as in OpenMW. */
    CellSlot *in = cellview_shown_interior();
    GXColor fog = k_exterior_fog;
    f32 density;
    if (in && cell_fog(&in->cell, &fog, &density)) {
        if (density > 0.0f)
            model_set_fog(distance * (1.0f - density), distance, NEAR_PLANE, clip_far, fog);
        else
            model_clear_fog();
    } else {
        fog = s_mode == MODE_INTERIOR ? (GXColor){ 0, 0, 0, 0xff } : k_exterior_fog;
        model_set_fog(distance * 0.5f, distance, NEAR_PLANE, clip_far, fog);
    }
    video_set_clear_color(fog);

    GXColor ambient, light;
    guVector toward_light;
    if (in && cell_lighting(&in->cell, &ambient, &light, &toward_light))
        model_set_lighting(ambient, light, toward_light);
    else
        model_reset_lighting();
    memset(&s_stats, 0, sizeof s_stats);
    if (s_draw_objects)
        actors_pose(view, &frustum);
    hitch_mark("posing");
    const GXRModeObj *mode = video_mode();
    if (s_viewport < 1.0f)
        GX_SetViewport(0, 0, mode->fbWidth * s_viewport, mode->efbHeight * s_viewport, 0, 1);
    model_begin(projection, view);
    cell_begin_frame();
    /* The land, then every cell's solid objects, then every cell's blended
     * ones, farthest first, so blending goes over all of them. */
    for (int i = 0; s_draw_land && i < cellslots_count(); i++) {
        CellSlot *s = cellslots_slot(i);
        if (s->state == SLOT_SHOWN && s->terrain_ok && in_3x3(s))
            terrain_draw(&s->terrain, view, &frustum, &s_stats);
    }
    for (int i = 0; s_draw_objects && i < cellslots_count(); i++) {
        CellSlot *s = cellslots_slot(i);
        if (s->state == SLOT_SHOWN && s->cell_ok && in_3x3(s))
            cell_draw(&s->cell, view, &frustum, &s_stats);
    }
    if (s_draw_objects)
        cell_draw_blended(view, &s_stats);
    model_end();
    if (s_viewport < 1.0f)
        GX_SetViewport(0, 0, mode->fbWidth, mode->efbHeight, 0, 1);
}

const CellDrawStats *cellview_draw_stats(void)
{
    return &s_stats;
}

void cellview_hold_camera(bool hold)
{
    s_hold_camera = hold;
}

static f32 heading_degrees(void)
{
    f32 heading = fmodf(s_yaw * 180.0f / (f32)M_PI, 360.0f);
    return heading < 0.0f ? heading + 360.0f : heading;
}

/* Which way the camera faces, to the nearest of eight. */
static const char *compass(void)
{
    static const char *const k_names[8] = { "north", "north-east", "east", "south-east",
                                            "south", "south-west", "west", "north-west" };
    return k_names[(int)((heading_degrees() + 22.5f) / 45.0f) % 8];
}

void cellview_camera(guVector *eye, guVector *forward)
{
    *eye = s_eye;
    forward_vector(forward, s_yaw, s_pitch);
}

bool cellview_busy(void)
{
    return s_mode != MODE_NONE && (s_place_camera || cellslots_pending() > 0);
}

void cellview_set_view(f32 yaw, f32 pitch)
{
    s_yaw = yaw;
    s_pitch = fmaxf(-MAX_PITCH, fminf(pitch, MAX_PITCH));
}

bool cellview_in_world(void)
{
    return s_mode != MODE_NONE && !s_place_camera;
}

bool cellview_playing(void)
{
    return cellview_in_world() && s_walking && !loadscreen_active();
}

bool cellview_in_interior(void)
{
    return s_mode == MODE_INTERIOR;
}

bool cellview_outdoors(void)
{
    if (s_mode != MODE_INTERIOR)
        return true;
    const CellSlot *in = cellview_shown_interior();
    return in && in->cell_ok && (in->cell.header->flags & GCL_FLAG_QUASI);
}

bool cellview_center(int *x, int *y)
{
    *x = s_center_x;
    *y = s_center_y;
    return s_mode == MODE_EXTERIOR && s_center_known;
}

bool cellview_walking(void)
{
    return s_walking;
}

bool cellview_shows_exterior(int x, int y)
{
    if (s_mode != MODE_EXTERIOR || !s_center_known || abs(x - s_center_x) > 1 ||
        abs(y - s_center_y) > 1)
        return false;
    const CellSlot *s = cellslots_find_exterior(x, y);
    return s ? s->state == SLOT_SHOWN : !exterior_exists(x, y);
}

int cellview_active_cells(CellSlot **out, int max)
{
    int n = 0;
    if (!cellview_in_world())
        return 0;
    for (int i = 0; i < cellslots_count() && n < max; i++) {
        CellSlot *s = cellslots_slot(i);
        if (s->state != SLOT_SHOWN || !s->cell_ok)
            continue;
        if (s_mode == MODE_INTERIOR ? s->interior : !s->interior && s_center_known && in_3x3(s))
            out[n++] = s;
    }
    return n;
}

void cellview_player_position(guVector *feet)
{
    *feet = feet_under_eye();
}

void cellview_player_rotation(float rot[3])
{
    /* OpenMW's camera pitch is the player's -rot[0]; its heading is kept
     * by Misc::normalizeAngle */
    double turns = s_yaw / (2.0 * M_PI) + 0.5;
    rot[0] = -s_pitch;
    rot[1] = 0.0f;
    rot[2] = (float)((turns - floor(turns) - 0.5) * 2.0 * M_PI);
}

bool cellview_cell_changed(void)
{
    return s_cell_changed;
}

void cellview_mark_cell_unchanged(void)
{
    s_cell_changed = false;
}

void cellview_eye(guVector *eye)
{
    *eye = s_eye;
}

const char *cellview_label(void)
{
    return s_label;
}

/* An exterior cell's name, for one the pack has no file for (only land or
 * sea there): its line in pack/extnames.txt, else the default line's. */
static const char *exterior_name(int x, int y)
{
    static int last_x, last_y;
    static const char *last;
    if (last && x == last_x && y == last_y)
        return last;
    const char *fallback = NULL, *found = NULL;
    for (size_t at = 0; s_ext_names && at < s_ext_names_size && !found;) {
        const char *line = s_ext_names + at;
        at += strlen(line) + 1;
        const char *tab2 = strchr(line, '\t') ? strchr(strchr(line, '\t') + 1, '\t') : NULL;
        int lx, ly;
        if (strncmp(line, "default\t", 8) == 0)
            fallback = line + 8;
        else if (tab2 && sscanf(line, "%d\t%d\t", &lx, &ly) == 2 && lx == x && ly == y)
            found = tab2 + 1;
    }
    last = found ? found : fallback;
    last_x = x;
    last_y = y;
    return last;
}

const char *cellview_exterior_name(f32 east, f32 north)
{
    const int x = (int)floorf(east / CELL_SIZE), y = (int)floorf(north / CELL_SIZE);
    CellSlot *s = cellslots_find_exterior(x, y);
    if (!s || s->state != SLOT_SHOWN)
        return NULL; /* still loading */
    return s->cell_ok ? s->cell.display_name : exterior_name(x, y);
}

const char *cellview_cell_name(void)
{
    if (!cellview_in_world())
        return NULL;
    if (s_mode == MODE_INTERIOR) {
        CellSlot *in = cellview_shown_interior();
        return in && in->cell_ok && in->cell.display_name[0] ? in->cell.display_name : s_label;
    }
    /* Outside: the exterior cell the player stands in, whose file has its
     * name; one with no file (land or sea only) has it in extnames.txt. */
    guVector feet;
    cellview_player_position(&feet);
    return cellview_exterior_name(feet.x, feet.y);
}

bool cellview_facing(char *name, size_t name_size, char *to, size_t to_size)
{
    if (s_facing_name[0]) {
        snprintf(name, name_size, "%s", s_facing_name);
        snprintf(to, to_size, "%s", "");
        return true;
    }
    if (!s_facing_door)
        return false;
    snprintf(name, name_size, "%s", s_door_name);
    snprintf(to, to_size, "%s", s_door_label);
    return true;
}

const char *cellview_message(void)
{
    return s_message_time > 0.0f && s_message_drawn ? s_message : "";
}

void cellview_where(char *out, size_t size)
{
    snprintf(out, size, "%s at %.0f %.0f %.0f, facing %.0f degrees", s_label, s_eye.x, s_eye.y,
             s_eye.z, heading_degrees());
}

/* What the shown cells add up to. */
typedef struct Totals {
    int cells;
    u32 objects, lights, terrain_triangles, kb;
    int models, models_failed, missing_textures, terrain_batches;
    f32 load_ms;
} Totals;

static Totals totals(void)
{
    Totals t = { 0 };
    for (int i = 0; i < CELLSLOTS_CELLS; i++) {
        CellSlot *s = cellslots_slot(i);
        if (s->state != SLOT_SHOWN)
            continue;
        t.cells++;
        t.objects += s->cell.ref_count;
        t.models += s->cell.model_count;
        t.lights += s->cell.light_count;
        t.models_failed += s->cell.models_failed;
        t.missing_textures += s->cell.missing_textures + s->terrain.missing_textures;
        t.terrain_triangles += s->terrain.triangles;
        t.terrain_batches += s->terrain.batch_count;
        t.kb += (u32)(s->arena.used / 1024);
        t.load_ms = s->load_ms;
    }
    return t;
}

/* The slot map (cell.slot_map): the 5 x 5 cells around the camera, north
 * up, each colored by its slot: shown in the 3x3 green, loaded ahead blue,
 * kept from before (loaded ahead for a way the camera didn't go) dark blue,
 * loading yellow, queued grey; the camera's cell outlined. */
#define MAP_CELL 12.0f

static void draw_slot_map(f32 left, f32 top)
{
    static const GXColor k_shown = { 0x50, 0xb0, 0x50, 0xe0 };
    static const GXColor k_ahead = { 0x50, 0x80, 0xd0, 0xe0 };
    static const GXColor k_kept = { 0x30, 0x40, 0x70, 0xe0 };
    static const GXColor k_loading = { 0xe0, 0xc0, 0x40, 0xe0 };
    static const GXColor k_queued = { 0x80, 0x80, 0x80, 0xc0 };
    static const GXColor k_empty = { 0x20, 0x20, 0x20, 0x80 };
    static const GXColor k_here = { 0xff, 0xff, 0xff, 0xff };
    for (int dy = 2; dy >= -2; dy--)
        for (int dx = -2; dx <= 2; dx++) {
            const CellSlot *s = cellslots_find_exterior(s_center_x + dx, s_center_y + dy);
            GXColor c = k_empty;
            if (s && s->state == SLOT_SHOWN)
                c = in_3x3(s) ? k_shown : in_ahead(s->x, s->y) ? k_ahead : k_kept;
            else if (s && (s->state == SLOT_LOADING || s->state == SLOT_LOADED))
                c = k_loading;
            else if (s && s->state == SLOT_QUEUED)
                c = k_queued;
            f32 px = left + (f32)(dx + 2) * MAP_CELL, py = top + (f32)(2 - dy) * MAP_CELL;
            draw2d_rect(px + 1.0f, py + 1.0f, MAP_CELL - 2.0f, MAP_CELL - 2.0f, c);
        }
    /* The camera can be up to BORDER_MARGIN into a cell before the 3x3
     * moves, so its cell isn't always the middle. */
    int here_x = (int)floorf(s_eye.x / CELL_SIZE) - s_center_x;
    int here_y = (int)floorf(s_eye.y / CELL_SIZE) - s_center_y;
    if (abs(here_x) <= 2 && abs(here_y) <= 2)
        draw2d_rect_outline(left + (f32)(here_x + 2) * MAP_CELL, top + (f32)(2 - here_y) * MAP_CELL,
                            MAP_CELL, MAP_CELL, 1.0f, k_here);
    debugtext_printf(left - 16.0f, top + 5.0f * MAP_CELL + 4.0f, 1, k_text_dim, "loads %4.0f ms",
                     cellslots_load_ms());
}

/* Text centered across the screen at y. */
static void draw_centered(f32 y, int scale, GXColor color, const char *text)
{
    f32 middle = (draw2d_left() + draw2d_right()) * 0.5f;
    debugtext_draw(middle - (f32)strlen(text) * 4.0f * (f32)scale, y, scale, color, text);
}

/* Text centered at y in font, or the debug font at scale without one. */
static void draw_text_in(const Font *font, f32 y, int scale, GXColor color, const char *text)
{
    if (!font) {
        draw_centered(y, scale, color, text);
        return;
    }
    f32 middle = (draw2d_left() + draw2d_right()) * 0.5f;
    font_draw_centered(font, middle, y, color, text);
}

/* Text over the world (messages, the prompt over a door): in the menus'
 * font (ui.font), like the rest of the interface. A Wii-specific choice:
 * OpenMW's tooltips and messages use the game's font. */
static const Font *world_font(void)
{
    return font_menu();
}

/* A message's next line, wrapped to the screen at spaces (or at '\n'):
 * how many bytes it shows; *next is where the line after it starts. */
#define MESSAGE_WIDTH  (UI_WIDTH - 2.0f * UI_SAFE_X - 32.0f)
#define MESSAGE_BOTTOM (UI_HEIGHT * 0.5f - 48.0f)
#define MESSAGE_MARGIN 12.0f /* round it, in a box */
static size_t message_line(const char *text, size_t *next)
{
    const Font *font = world_font();
    if (font)
        return fontlayout_line(font_data(font), text, MESSAGE_WIDTH, next);
    size_t chars = (size_t)(MESSAGE_WIDTH / 16.0f); /* the debug font at scale 2 */
    size_t len = strcspn(text, "\n");
    if (len <= chars) {
        *next = len + (text[len] == '\n');
        return len;
    }
    size_t cut = chars; /* back to the last space that fits */
    while (cut > 0 && text[cut] != ' ')
        cut--;
    len = cut ? cut : chars;
    *next = len + (text[len] == ' ');
    return len;
}

/* A message, wrapped, each line centered; its last line's top at bottom,
 * so a longer one grows upwards. In a box over a window, where it couldn't be
 * read otherwise. */
static void draw_message(f32 bottom, GXColor color, const char *text, bool box)
{
    s_message_drawn = true;
    const Font *font = world_font();
    f32 line_height = font ? font_line_height(font) : 16.0f;
    int lines = 0;
    f32 width = 0.0f;
    for (size_t at = 0, next; text[at]; at += next ? next : 1) {
        size_t len = message_line(text + at, &next);
        width = fmaxf(width, font ? uitext_part_width(text + at, len) : (f32)len * 16.0f);
        lines++;
    }
    f32 y = bottom - (f32)(lines > 0 ? lines - 1 : 0) * line_height;
    if (box)
        uitext_panel((UI_WIDTH - width) * 0.5f - MESSAGE_MARGIN, y - MESSAGE_MARGIN,
                     width + 2.0f * MESSAGE_MARGIN,
                     (f32)lines * line_height + 2.0f * MESSAGE_MARGIN);
    char line[256];
    for (size_t at = 0, next; text[at]; at += next ? next : 1) {
        size_t len = message_line(text + at, &next);
        snprintf(line, sizeof line, "%.*s", (int)len, text + at);
        draw_text_in(font, y, 2, color, line);
        y += line_height;
    }
}

/* A dot where the view points, what it faces, and the last message. */
static void draw_facing(void)
{
    if (s_walking) {
        f32 middle = (draw2d_left() + draw2d_right()) * 0.5f;
        draw2d_rect(middle - 1.0f, UI_HEIGHT * 0.5f - 1.0f, 2.0f, 2.0f, k_text);
    }
    if (s_facing_name[0])
        draw_text_in(world_font(), UI_HEIGHT * 0.5f + 16.0f, 2, k_text, s_facing_name);
    if (s_facing_door) {
        const Font *font = world_font();
        f32 y = UI_HEIGHT * 0.5f + 16.0f;
        char line[160];
        draw_text_in(font, y, 2, k_text, s_door_name[0] ? s_door_name : "Door");
        snprintf(line, sizeof line, "%s%s%s", s_door_label[0] ? "to " : "", s_door_label,
                 s_door_locked ? (s_door_label[0] ? " (locked)" : "(locked)") : "");
        draw_text_in(font, y + (font ? font_line_height(font) : 20.0f), 1, k_text, line);
    }
    if (s_message_time > 0.0f)
        draw_message(MESSAGE_BOTTOM, k_warn, s_message, false);
}

void cellview_draw_message(void)
{
    if (s_message_time > 0.0f && !s_place_camera && !talking_is_open())
        draw_message(MESSAGE_BOTTOM, k_warn, s_message, true);
}

void cellview_draw_2d(f32 x, f32 y)
{
    if (!s_has_cells) {
        const f32 w = draw2d_right() - UI_SAFE_X - x;
        y += uitext_draw(x, y, w, k_text, "No cells to show");
        uitext_draw(x, y, w, k_text_dim,
                    "Build the pack again with guarconv pack build and copy it to guar/data");
        return;
    }
    if (s_place_camera && s_mode != MODE_NONE)
        return; /* the loading screen (ui/loadscreen.h) */
    if (guimode_covered())
        return; /* the window hides the page's text, as OpenMW's hides the HUD */
    draw_facing();
    if (!debugoverlay_visible())
        return; /* a clean view: only what belongs to playing */
    /* Short lines in the corners, each corner one subject, only what helps
     * debugging: top left the place (and loading or what failed), top right
     * the camera, then the slots; what's drawn goes with the frame times,
     * bottom right (debugoverlay_printf). */
    char place[4][160];
    GXColor place_colors[4];
    int n = 0;
    place_colors[n] = k_text;
    if (s_mode == MODE_EXTERIOR)
        snprintf(place[n++], sizeof place[0], "%s, facing %s", s_label, compass());
    else
        snprintf(place[n++], sizeof place[0], "%s", s_label);
    Totals t = totals();
    int pending = cellslots_pending();
    CellSlot *in = cellview_shown_interior();
    if (s_mode == MODE_INTERIOR && !in) {
        place_colors[n] = k_text_dim;
        snprintf(place[n++], sizeof place[0], "Loading...");
    } else if (in && !in->cell_ok) {
        place_colors[n] = k_warn;
        snprintf(place[n++], sizeof place[0], "Couldn't load it; the log says why");
    } else if (pending) {
        place_colors[n] = k_text_dim;
        snprintf(place[n++], sizeof place[0], "Loading %d cell%s", pending,
                 pending == 1 ? "" : "s");
    }
    if (t.models_failed || t.missing_textures) {
        place_colors[n] = k_warn;
        snprintf(place[n++], sizeof place[0], "%d models failed, %d textures missing",
                 t.models_failed, t.missing_textures);
    }
    const char *place_text[4];
    for (int i = 0; i < n; i++)
        place_text[i] = place[i];
    debugoverlay_lines(debugoverlay_left(), DEBUGOVERLAY_MARGIN_Y, false, n, place_text,
                       place_colors);

    char camera[2][64];
    snprintf(camera[0], sizeof camera[0], "At %.0f %.0f %.0f", s_eye.x, s_eye.y, s_eye.z);
    if (s_walking)
        snprintf(camera[1], sizeof camera[1], "%s", player_on_ground() ? "Walking" : "Falling");
    else
        snprintf(camera[1], sizeof camera[1], "Flying (tcl to walk)");
    const char *camera_text[2] = { camera[0], camera[1] };
    const GXColor camera_colors[2] = { k_text, k_text };
    f32 below = debugoverlay_lines(debugoverlay_right(), DEBUGOVERLAY_MARGIN_Y, true, 2,
                                   camera_text, camera_colors);
    /* 40 to the left: the map's "loads" line is wider than the map. */
    if (s_slot_map && s_mode == MODE_EXTERIOR && s_center_known)
        draw_slot_map(debugoverlay_right() - 5 * MAP_CELL - 40.0f, below + 8.0f);

    debugoverlay_printf(k_text, "Drawn %u, culled %u", (unsigned)s_stats.drawn,
                        (unsigned)s_stats.culled);
    debugoverlay_printf(k_text, "%u triangles", (unsigned)s_stats.triangles);
}

static void memcheck_slot(CellSlot *s)
{
    bool cell_ok = cell_intact(&s->cell);
    bool land_ok = terrain_intact(&s->terrain);
    if (cell_ok && land_ok) {
        console_printf("%s: unchanged since it loaded", s->label);
        log_info("memcheck", "%s: unchanged", s->label);
        return;
    }
    log_warn("memcheck", "%s: %s%s changed in memory", s->label, !cell_ok ? "its cell file " : "",
             !land_ok ? "its land" : "");
    console_printf("%s: CHANGED in memory: %s%s", s->label, !cell_ok ? "the cell file " : "",
                   !land_ok ? "land" : "");
}

void cellview_shutdown(void)
{
    cellslots_shutdown();
}

void cellview_memcheck(void)
{
    int checked = 0;
    for (int i = 0; i < cellslots_count(); i++) {
        CellSlot *s = cellslots_slot(i);
        if (s->state == SLOT_SHOWN) {
            memcheck_slot(s);
            checked++;
        }
    }
    if (!checked)
        console_print("cell: nothing loaded");
}

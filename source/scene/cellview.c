#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <ogc/lwp_watchdog.h>

#include "core/console.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "core/mem2.h"
#include "core/pack.h"
#include "core/settings.h"
#include "gfx/debugtext.h"
#include "gfx/video.h"
#include "input/input.h"
#include "scene/cell.h"
#include "scene/cellview.h"
#include "scene/model.h"
#include "scene/terrain.h"

#define CELL_ARENA_SIZE (16 * 1024 * 1024)
#define CELLS_LIST      "pack/cells.txt"
/* Different textures one cell can use; the busiest use a few hundred. */
#define TEXTURE_CACHE_SIZE 1024
#define DEFAULT_CELL       "Seyda Neen, Census and Excise Office"

/* Camera, in Morrowind units (about 1.4 cm) and radians per second. */
#define MOVE_SPEED    400.0f
#define FAST_FACTOR   4.0f
#define TURN_SPEED    2.2f
#define MAX_PITCH     1.5f
#define EYE_HEIGHT    110.0f /* above a door's destination, which is at the feet */
#define FIELD_OF_VIEW 60.0f  /* vertical, degrees: OpenMW's default */
#define NEAR_PLANE    5.0f

/* How far the camera sees: the far plane and where fog ends. A little
 * under OpenMW's default viewing distance (7168), to be tuned with terrain
 * in Phase 4 ("set view.distance"). Exteriors have no weather yet, so
 * their fog is a plain grey-blue from halfway out. */
static float s_view_distance = 6144.0f;
static const GXColor k_exterior_fog = { 0x84, 0x94, 0xa4, 0xff };

static const GXColor k_text = { 0xf0, 0xe6, 0xd2, 0xff };
static const GXColor k_text_dim = { 0xb0, 0xa0, 0x88, 0xff };
static const GXColor k_warn = { 0xff, 0x90, 0x70, 0xff };

static Arena s_arena;
static bool s_has_cells;
static Cell s_cell;
static bool s_loaded;
static f32 s_load_ms;
static char s_wanted[256]; /* pack name of the cell to load next ("" for none) */
static bool s_wanted_exterior;
static int s_wanted_x, s_wanted_y;
static Terrain s_terrain;
static TextureCache s_cache; /* textures shared by the cell's models and its terrain */
static char s_wanted_label[128];
static char s_label[128];
static CellDrawStats s_stats;

static guVector s_eye;
static f32 s_yaw, s_pitch;

static bool find_interior(const char *text, char *pack_name, size_t pack_size, char *label,
                          size_t label_size);
static void cmd_coc(int argc, char **argv);
static void cmd_coe(int argc, char **argv);
static void cmd_cells(int argc, char **argv);

void cellview_init(void)
{
    settings_add_float("view.distance", &s_view_distance, 1024.0f, 16384.0f,
                       "how far the camera sees, in game units (fog ends there)");
    void *memory = mem2_take(CELL_ARENA_SIZE, "cell arena");
    arena_init(&s_arena, "cell", memory, memory ? CELL_ARENA_SIZE : 0);

    console_add_command("coc", "coc \"<name>\"      go to an interior cell", cmd_coc);
    console_add_command("coe", "coe <x> <y>       go to an exterior cell", cmd_coe);
    console_add_command("cells", "cells <text>      list interiors whose names contain text",
                        cmd_cells);

    s_has_cells = pack_is_open() && pack_find(CELLS_LIST) != NULL;
    if (!s_has_cells) {
        log_info("cell", "no cells in the pack: build it again with guarconv pack build");
        return;
    }
    /* Where the game starts, or else the first interior in the list. */
    if (!find_interior(DEFAULT_CELL, s_wanted, sizeof s_wanted, s_wanted_label,
                       sizeof s_wanted_label))
        find_interior("", s_wanted, sizeof s_wanted, s_wanted_label, sizeof s_wanted_label);
}

bool cellview_has_cells(void)
{
    return s_has_cells;
}

const Arena *cellview_arena(void)
{
    return &s_arena;
}

/* Finds an interior in pack/cells.txt: the one named exactly (ignoring
 * case), or else the first whose name contains the text. Lines are
 * "int|ext <tab> pack name <tab> name". */
static bool find_interior(const char *text, char *pack_name, size_t pack_size, char *label,
                          size_t label_size)
{
    char *list = gamedata_load_text(CELLS_LIST, NULL);
    if (!list)
        return false;
    bool found = false;
    size_t text_len = strlen(text);
    for (int exact = 1; exact >= 0 && !found; exact--) {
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
    if (!find_interior(text, s_wanted, sizeof s_wanted, s_wanted_label, sizeof s_wanted_label)) {
        console_printf("no interior cell named \"%s\" in the pack (try cells %s)", text, text);
        return;
    }
    s_wanted_exterior = false;
    console_printf("going to %s", s_wanted_label);
}

static void cmd_coe(int argc, char **argv)
{
    if (argc < 3) {
        console_print("coe <x> <y>, e.g. coe -2 -9 (Seyda Neen)");
        return;
    }
    int x = atoi(argv[1]), y = atoi(argv[2]);
    char name[64], land[64];
    snprintf(name, sizeof name, "cells/ext/%d,%d.gcl", x, y);
    snprintf(land, sizeof land, "terrain/%d,%d.gtr", x, y);
    if (!pack_find(name) && !pack_find(land)) {
        console_printf("exterior %d, %d has no land or objects in the pack", x, y);
        return;
    }
    snprintf(s_wanted, sizeof s_wanted, "%s", name);
    s_wanted_exterior = true;
    s_wanted_x = x;
    s_wanted_y = y;
    snprintf(s_wanted_label, sizeof s_wanted_label, "Exterior %d, %d", x, y);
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

static void load_wanted(void)
{
    if (!s_wanted[0])
        return;
    /* Safe: video_end_frame() waited for the GPU to finish the last frame. */
    arena_reset(&s_arena);
    snprintf(s_label, sizeof s_label, "%s", s_wanted_label);
    u64 start = gettime();
    memset(&s_cell, 0, sizeof s_cell);
    memset(&s_terrain, 0, sizeof s_terrain);
    bool cell_ok = false, terrain_ok = false;
    gamedata_take_stats(); /* count this load's reads */
    if (texture_cache_init(&s_cache, &s_arena, TEXTURE_CACHE_SIZE)) {
        /* An exterior may have land without objects, or objects without land.
         * Files first, then every texture they use, each in pack order. */
        if (s_wanted_exterior)
            terrain_ok = terrain_load(&s_terrain, s_wanted_x, s_wanted_y, &s_arena, &s_cache);
        if (!s_wanted_exterior || pack_find(s_wanted))
            cell_ok = cell_load(&s_cell, s_wanted, &s_arena, &s_cache);
        texture_cache_load(&s_cache, &s_arena);
        if (terrain_ok)
            terrain_take_textures(&s_terrain, &s_cache, &s_arena);
        if (cell_ok)
            cell_take_textures(&s_cell, &s_cache);
    }
    GamedataStats io = gamedata_take_stats();
    /* Half-loaded data isn't drawn (or checked by memcheck). */
    if (!terrain_ok)
        memset(&s_terrain, 0, sizeof s_terrain);
    if (!cell_ok)
        memset(&s_cell, 0, sizeof s_cell);
    s_load_ms = ticks_to_microsecs(gettime() - start) / 1000.0f;
    s_wanted[0] = '\0';
    s_loaded = cell_ok || terrain_ok;
    if (!s_loaded)
        return;

    s_pitch = 0.0f;
    if (cell_ok)
        cell_start(&s_cell, &s_eye, &s_yaw);
    f32 ground;
    if (s_wanted_exterior && terrain_ok) {
        /* coe puts you in the middle of the cell, on the ground. */
        s_eye.x = (s_wanted_x + 0.5f) * 8192.0f;
        s_eye.y = (s_wanted_y + 0.5f) * 8192.0f;
        s_yaw = 0.0f;
        s_eye.z = terrain_height(&s_terrain, s_eye.x, s_eye.y, &ground) ? ground : 0.0f;
    }
    s_eye.z += EYE_HEIGHT;
    log_info("cell",
             "%s: %u objects, %d models (%d failed), %u terrain triangles, %u KB, loaded "
             "in %.0f ms (%u reads, %u KB, %u ms of it reading)",
             s_label, (unsigned)s_cell.ref_count, s_cell.model_count, s_cell.models_failed,
             (unsigned)s_terrain.triangles, (unsigned)(s_arena.used / 1024), s_load_ms,
             (unsigned)io.reads, (unsigned)(io.bytes / 1024), (unsigned)(io.microseconds / 1000));
}

static void forward_vector(guVector *forward, f32 yaw, f32 pitch)
{
    /* Yaw 0 looks along +Y (north) and turns clockwise, as Morrowind's does. */
    forward->x = sinf(yaw) * cosf(pitch);
    forward->y = cosf(yaw) * cosf(pitch);
    forward->z = sinf(pitch);
}

void cellview_update(void)
{
    load_wanted();
    if (!s_loaded)
        return;
    f32 dt = 1.0f / video_refresh_hz();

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
    f32 up_amount = (f32)(input_held(ACTION_TAB_NEXT) - input_held(ACTION_TAB_PREV));
    f32 speed = MOVE_SPEED * dt * (input_held(ACTION_ACTIVATE) ? FAST_FACTOR : 1.0f);

    guVector forward;
    forward_vector(&forward, s_yaw, s_pitch);
    guVector right = { cosf(s_yaw), -sinf(s_yaw), 0.0f };
    s_eye.x += (forward.x * forward_amount + right.x * side_amount) * speed;
    s_eye.y += (forward.y * forward_amount + right.y * side_amount) * speed;
    s_eye.z += (forward.z * forward_amount + up_amount) * speed;
}

void cellview_draw_3d(void)
{
    if (!s_loaded)
        return;
    guVector forward, target, up = { 0.0f, 0.0f, 1.0f };
    forward_vector(&forward, s_yaw, s_pitch);
    target.x = s_eye.x + forward.x;
    target.y = s_eye.y + forward.y;
    target.z = s_eye.z + forward.z;
    Mtx view;
    guLookAt(view, &s_eye, &up, &target);

    f32 aspect = video_is_widescreen() ? 16.0f / 9.0f : 4.0f / 3.0f;
    Mtx44 projection;
    guPerspective(projection, FIELD_OF_VIEW, aspect, NEAR_PLANE, s_view_distance);
    Frustum frustum;
    frustum.tan_half_y = tanf(FIELD_OF_VIEW * 0.5f * (f32)M_PI / 180.0f);
    frustum.tan_half_x = frustum.tan_half_y * aspect;
    frustum.near = NEAR_PLANE;
    frustum.far = s_view_distance;

    /* Interiors: OpenMW's fog without distant land, from view distance x
     * (1 - the cell's fog density) to the view distance; no fog at density
     * 0. The background is the fog color, as in OpenMW. */
    GXColor fog;
    f32 density;
    if (cell_fog(&s_cell, &fog, &density)) {
        if (density > 0.0f)
            model_set_fog(s_view_distance * (1.0f - density), s_view_distance, NEAR_PLANE,
                          s_view_distance, fog);
        else
            model_clear_fog();
    } else {
        fog = k_exterior_fog;
        model_set_fog(s_view_distance * 0.5f, s_view_distance, NEAR_PLANE, s_view_distance, fog);
    }
    video_set_clear_color(fog);

    GXColor ambient, light;
    guVector toward_light;
    if (cell_lighting(&s_cell, &ambient, &light, &toward_light))
        model_set_lighting(ambient, light, toward_light);
    else
        model_reset_lighting();
    memset(&s_stats, 0, sizeof s_stats);
    model_begin(projection, view);
    terrain_draw(&s_terrain, view, &frustum, &s_stats);
    cell_draw(&s_cell, view, &frustum, &s_stats);
    model_end();
}

void cellview_draw_2d(f32 x, f32 y)
{
    if (!s_has_cells) {
        debugtext_draw(x, y, 2, k_text, "No cells to show");
        debugtext_draw(x, y + 24.0f, 1, k_text_dim,
                       "Build the pack again with guarconv pack build and copy it to guar/data");
        return;
    }
    debugtext_draw(x, y, 2, k_text, s_label);
    if (!s_loaded) {
        debugtext_draw(x, y + 20.0f, 1, k_warn, "Couldn't load it; the log says why");
        return;
    }
    debugtext_printf(x, y + 20.0f, 1, k_text, "%u objects, %d models, %u KB, loaded in %.0f ms",
                     (unsigned)s_cell.ref_count, s_cell.model_count,
                     (unsigned)(s_arena.used / 1024), s_load_ms);
    debugtext_printf(x, y + 32.0f, 1, k_text,
                     "Drawn %u, culled %u, %u triangles; %u lights, %u light loads",
                     (unsigned)s_stats.drawn, (unsigned)s_stats.culled, (unsigned)s_stats.triangles,
                     (unsigned)s_cell.light_count, (unsigned)s_stats.light_loads);
    if (s_cell.models_failed || s_cell.missing_textures || s_terrain.missing_textures)
        debugtext_printf(x, y + 44.0f, 1, k_warn, "%d models failed to load, %d textures missing",
                         s_cell.models_failed,
                         s_cell.missing_textures + s_terrain.missing_textures);
    else if (s_terrain.header)
        debugtext_printf(x, y + 44.0f, 1, k_text, "Terrain: %u triangles, %u of %d batches drawn",
                         (unsigned)s_terrain.triangles, (unsigned)s_stats.terrain_batches,
                         s_terrain.batch_count);
    f32 heading = fmodf(s_yaw * 180.0f / (f32)M_PI, 360.0f);
    if (heading < 0.0f)
        heading += 360.0f;
    debugtext_printf(x, y + 56.0f, 1, k_text_dim, "At %.0f %.0f %.0f, facing %.0f degrees", s_eye.x,
                     s_eye.y, s_eye.z, heading);
    debugtext_draw(x, y + 70.0f, 1, k_text_dim,
                   "Move: stick or D-pad   Look: C-stick or point at the edges");
    debugtext_draw(x, y + 82.0f, 1, k_text_dim,
                   "Up/down: R/L or 2/1   Hold A: faster   Console: coc, coe, cells");
}

void cellview_memcheck(void)
{
    if (!s_loaded) {
        console_print("cell: nothing loaded");
        return;
    }
    int changed = 0;
    const char *first = NULL;
    bool cell_ok = cell_intact(&s_cell, &changed, &first);
    bool land_ok = terrain_intact(&s_terrain);
    if (cell_ok && land_ok) {
        console_printf("cell %s: unchanged since it loaded (%d models)", s_label,
                       s_cell.model_count);
        log_info("memcheck", "cell %s: unchanged", s_label);
        return;
    }
    if (!cell_ok && changed == 0)
        log_warn("memcheck", "cell %s: its own file changed in memory", s_label);
    if (changed > 0)
        log_warn("memcheck", "cell %s: %d of %d models changed in memory (first: %s)", s_label,
                 changed, s_cell.model_count, first ? first : "?");
    if (!land_ok)
        log_warn("memcheck", "cell %s: its land changed in memory", s_label);
    console_printf("cell %s: CHANGED in memory: %s%s%s", s_label,
                   !cell_ok && changed == 0 ? "the cell file " : "",
                   changed > 0 ? "models (the log names one) " : "", !land_ok ? "land" : "");
}

#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <ogc/lwp_watchdog.h>

#include "core/console.h"
#include "core/log.h"
#include "core/gamedata.h"
#include "gfx/debugtext.h"
#include "gfx/video.h"
#include "input/input.h"
#include "scene/model.h"
#include "scene/modelviewer.h"

#define VIEWER_ARENA_SIZE (8 * 1024 * 1024)

/* Holding left or right steps through models: the first step at once, then
 * after REPEAT_DELAY frames one every REPEAT_EVERY frames. */
#define REPEAT_DELAY 20
#define REPEAT_EVERY 3

#define TURN_SPEED 0.04f /* radians per frame at full stick */
#define ZOOM_SPEED 1.02f /* distance factor per frame */
#define MIN_PITCH  -1.4f
#define MAX_PITCH  1.4f

static const GXColor k_text = { 0xf0, 0xe6, 0xd2, 0xff };
static const GXColor k_text_dim = { 0xb0, 0xa0, 0x88, 0xff };
static const GXColor k_warn = { 0xff, 0x90, 0x70, 0xff };

static Arena s_arena;
static char *s_list;          /* the list file, from the heap once at start-up */
static const char **s_models; /* pointers into s_list */
static int s_model_count;
static int s_held_frames;  /* how long left or right has been held */
static int s_current = -1; /* index of the model shown */
static int s_wanted;       /* index to show next; loaded in modelviewer_update() */
static Model s_model;
static bool s_loaded;
static f32 s_load_ms;

/* Camera: orbits the model's center at a multiple of its radius. */
static f32 s_yaw, s_pitch, s_distance;

/* Stress test: draw the model grid x grid times ("grid" command), to
 * measure what each draw call costs on the Wii. */
#define MAX_GRID 30
static int s_grid = 1;

static void cmd_view(int argc, char **argv);
static void cmd_grid(int argc, char **argv);

static void reset_camera(void)
{
    /* From the front right and a little above, like the converter's preview. */
    s_yaw = 0.5f;
    s_pitch = 0.4f;
    s_distance = 2.6f;
}

void modelviewer_init(void)
{
    void *memory = memalign(32, VIEWER_ARENA_SIZE);
    if (!memory)
        log_error("viewer", "no memory for the %u MB viewer arena", VIEWER_ARENA_SIZE >> 20);
    arena_init(&s_arena, "viewer", memory, VIEWER_ARENA_SIZE);
    console_add_command("view", "view [n|name]     list models, or show model n or the next match",
                        cmd_view);
    console_add_command("grid", "grid <n>          draw the model n x n times (draw-call test)",
                        cmd_grid);

    /* The pack lists its models; loose files come with models.txt. */
    const char *list_name = gamedata_from_pack() ? "pack/models.txt" : "models.txt";
    s_list = gamedata_load_text(list_name, NULL);
    if (!s_list) {
        log_info("viewer", "no %s: convert models with guarconv pack build", list_name);
        return;
    }
    int lines = 1;
    for (const char *c = s_list; *c; c++)
        lines += (*c == '\n');
    s_models = malloc(sizeof *s_models * (size_t)lines);
    if (!s_models) {
        log_error("viewer", "no memory for the model list");
        return;
    }
    /* One path per line; blank lines and spaces around names are ignored. */
    for (char *line = strtok(s_list, "\r\n"); line && s_model_count < lines;
         line = strtok(NULL, "\r\n")) {
        while (*line == ' ' || *line == '\t')
            line++;
        char *end = line + strlen(line);
        while (end > line && (end[-1] == ' ' || end[-1] == '\t'))
            *--end = '\0';
        if (*line)
            s_models[s_model_count++] = line;
    }
    log_info("viewer", "%d models in %s", s_model_count, list_name);
    s_wanted = 0;
    reset_camera();
}

bool modelviewer_has_models(void)
{
    return s_model_count > 0;
}

const Arena *modelviewer_arena(void)
{
    return &s_arena;
}

static void load_wanted(void)
{
    if (s_wanted == s_current || s_model_count == 0)
        return;
    s_current = s_wanted;
    /* Safe: video_end_frame() waited for the GPU to finish the last frame. */
    arena_reset(&s_arena);
    u64 start = gettime();
    s_loaded = model_load(&s_model, s_models[s_current], &s_arena, NULL);
    s_load_ms = ticks_to_microsecs(gettime() - start) / 1000.0f;
    if (s_loaded)
        log_info("viewer", "%s: %d batches, %u triangles, %u KB, loaded in %.0f ms",
                 s_models[s_current], model_batch_count(&s_model),
                 (unsigned)model_triangle_count(&s_model), (unsigned)(s_arena.used / 1024),
                 s_load_ms);
}

void modelviewer_update(void)
{
    if (s_model_count == 0)
        return;
    int step = input_held(ACTION_UI_RIGHT) - input_held(ACTION_UI_LEFT);
    s_held_frames = step ? s_held_frames + 1 : 0;
    bool move = s_held_frames == 1 || (s_held_frames > REPEAT_DELAY &&
                                       (s_held_frames - REPEAT_DELAY) % REPEAT_EVERY == 0);
    if (step && move)
        s_wanted = (s_current + step + s_model_count) % s_model_count;
    if (s_wanted != s_current)
        reset_camera();
    load_wanted();

    s_yaw += (input_move_x() + input_look_x()) * TURN_SPEED;
    s_pitch += (input_move_y() + input_look_y()) * TURN_SPEED;
    if (s_pitch < MIN_PITCH)
        s_pitch = MIN_PITCH;
    if (s_pitch > MAX_PITCH)
        s_pitch = MAX_PITCH;
    if (input_held(ACTION_UI_UP))
        s_distance /= ZOOM_SPEED;
    if (input_held(ACTION_UI_DOWN))
        s_distance *= ZOOM_SPEED;
    if (s_distance < 0.3f)
        s_distance = 0.3f;
    if (s_distance > 20.0f)
        s_distance = 20.0f;
}

void modelviewer_draw_3d(void)
{
    if (!s_loaded)
        return;
    guVector center;
    f32 radius;
    model_bounds(&s_model, &center, &radius);
    /* Copies sit 2.2 radii apart around the model's place; frame them all. */
    f32 spacing = radius * 2.2f;
    if (s_grid > 1)
        radius = spacing * (f32)s_grid * 0.75f;

    /* Z is up. Yaw 0 looks along +Y (Morrowind's north). */
    f32 dist = radius * s_distance;
    guVector eye = {
        center.x + dist * cosf(s_pitch) * sinf(s_yaw),
        center.y - dist * cosf(s_pitch) * cosf(s_yaw),
        center.z + dist * sinf(s_pitch),
    };
    guVector up = { 0.0f, 0.0f, 1.0f };
    Mtx view;
    guLookAt(view, &eye, &up, &center);

    f32 aspect = video_is_widescreen() ? 16.0f / 9.0f : 4.0f / 3.0f;
    f32 near = dist - radius * 1.5f;
    if (near < dist * 0.02f)
        near = dist * 0.02f;
    Mtx44 projection;
    guPerspective(projection, 50.0f, aspect, near, dist + radius * 2.0f);

    model_reset_lighting();
    model_clear_fog();
    model_begin(projection, view);
    f32 first = -0.5f * spacing * (f32)(s_grid - 1);
    for (int gy = 0; gy < s_grid; gy++) {
        for (int gx = 0; gx < s_grid; gx++) {
            Mtx at;
            guMtxTrans(at, first + spacing * (f32)gx, first + spacing * (f32)gy, 0.0f);
            model_draw(&s_model, view, at);
        }
    }
    model_end();
}

void modelviewer_draw_2d(f32 x, f32 y)
{
    if (s_model_count == 0) {
        debugtext_draw(x, y, 2, k_text, "No models to view");
        debugtext_draw(x, y + 24.0f, 1, k_text_dim,
                       "Convert some with guarconv mesh convert and copy them to guar/data");
        return;
    }
    debugtext_printf(x, y, 2, k_text, "Model %d/%d", s_current + 1, s_model_count);
    debugtext_draw(x, y + 20.0f, 1, k_text, s_models[s_current]);
    if (!s_loaded) {
        debugtext_draw(x, y + 34.0f, 1, k_warn, "Couldn't load it; the log says why");
    } else {
        debugtext_printf(x, y + 34.0f, 1, k_text_dim,
                         "%d batches, %u triangles, %d textures, %u KB, %.0f ms to load",
                         model_batch_count(&s_model), (unsigned)model_triangle_count(&s_model),
                         model_texture_count(&s_model), (unsigned)(s_arena.used / 1024), s_load_ms);
        if (s_model.missing_textures)
            debugtext_printf(x, y + 46.0f, 1, k_warn, "%d textures missing (drawn untextured)",
                             s_model.missing_textures);
    }
    if (s_grid > 1)
        debugtext_printf(x, y + 74.0f, 1, k_warn, "Grid test: %d copies, %d draw calls",
                         s_grid * s_grid, s_grid * s_grid * model_batch_count(&s_model));
    if (s_model_count > 1)
        debugtext_draw(x, y + 62.0f, 1, k_text_dim,
                       "Stick: turn   D-pad up/down: zoom   left/right (hold): next model");
    else
        debugtext_draw(
            x, y + 62.0f, 1, k_text_dim,
            "Stick: turn   D-pad up/down: zoom   (build a pack to page through every model)");
}

static void cmd_grid(int argc, char **argv)
{
    int n = argc > 1 ? atoi(argv[1]) : 1;
    if (n < 1 || n > MAX_GRID) {
        console_printf("grid 1 to %d (1 turns it off)", MAX_GRID);
        return;
    }
    s_grid = n;
    console_printf("drawing %d copies: %d draw calls", n * n, n * n * model_batch_count(&s_model));
}

static void cmd_view(int argc, char **argv)
{
    if (argc < 2) {
        if (s_model_count == 0)
            console_print("no models: convert some with guarconv pack build");
        /* Long lists: the ones around the current model. */
        int first = s_model_count > 20 ? s_current - 5 : 0;
        if (first < 0)
            first = 0;
        for (int i = first; i < s_model_count && i < first + 20; i++)
            console_printf("%c%5d %s", i == s_current ? '>' : ' ', i + 1, s_models[i]);
        if (s_model_count > 20)
            console_printf("%d models; view <n> or view <part of a name>", s_model_count);
        return;
    }
    int n = atoi(argv[1]);
    if (n < 1 || n > s_model_count) {
        /* Not a number: the next model whose name contains the text. */
        for (int i = 1; i <= s_model_count && n < 1; i++) {
            int candidate = (s_current + i) % s_model_count;
            if (strstr(s_models[candidate], argv[1]))
                n = candidate + 1;
        }
        if (n < 1) {
            console_printf("no model matches %s (or pick 1 to %d)", argv[1], s_model_count);
            return;
        }
    }
    s_wanted = n - 1;
    console_printf("showing %d: %s", n, s_models[n - 1]);
    reset_camera();
}

void modelviewer_memcheck(void)
{
    if (!s_loaded) {
        console_print("viewer: no model loaded");
        return;
    }
    bool ok = model_intact(&s_model);
    console_printf("viewer %s: %s", s_models[s_current],
                   ok ? "unchanged since it loaded" : "CHANGED in memory");
    if (ok)
        log_info("memcheck", "viewer %s: unchanged", s_models[s_current]);
    else
        log_warn("memcheck", "viewer %s: changed in memory", s_models[s_current]);
}

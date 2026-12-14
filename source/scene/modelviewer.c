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
#include "scene/assets.h"
#include "scene/model.h"
#include "scene/modelviewer.h"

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

typedef enum ViewState { VIEW_NONE, VIEW_LOADING, VIEW_SHOWN, VIEW_FAILED } ViewState;

static char *s_list;          /* the list file, from the heap once at start-up */
static const char **s_models; /* pointers into s_list */
static int s_model_count;
static int s_held_frames;  /* how long left or right has been held */
static int s_current = -1; /* index of the model shown */
static int s_wanted;       /* index to show next; asked for in modelviewer_update() */
static AssetId s_model = ASSET_NONE;
static ViewState s_state;
static u64 s_load_start;
static f32 s_load_ms;

/* Camera: orbits the model's center at a multiple of its radius. */
static f32 s_yaw, s_pitch, s_distance;

/* Stress test: draw the model grid x grid times ("grid" command), to
 * measure what each draw call costs on the Wii. A mixed grid spreads the
 * copies over the shown model and the ones after it in the list, each
 * model's copies in a row as the cell page draws them, to see whether many
 * different models cost more than one model over and over. */
#define MAX_GRID 30
#define MAX_MIX  32
static int s_grid = 1;
static AssetId s_mix[MAX_MIX - 1];         /* the other models in a mixed grid */
static int s_mix_count = 1;                /* models in the grid, the shown one too */
static u32 s_grid_lists, s_grid_triangles; /* what the last frame drew */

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
    console_add_command("view", "view [n|name]     list models, or show model n or the next match",
                        cmd_view);
    console_add_command(
        "grid", "grid <n> [m]      draw n x n copies of this and the next m-1 models", cmd_grid);
    for (int i = 0; i < MAX_MIX - 1; i++)
        s_mix[i] = ASSET_NONE;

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

/* The model shown, once it's loaded. */
static const Model *shown_model(void)
{
    return s_state == VIEW_SHOWN ? assets_model(s_model) : NULL;
}

/* Main loop, before drawing: the GPU is done with them. */
static void release_mix(void)
{
    assets_release_all(s_mix, MAX_MIX - 1);
    s_mix_count = 1;
}

static void load_wanted(void)
{
    if (s_wanted == s_current || s_model_count == 0)
        return;
    s_current = s_wanted;
    /* Main loop, before drawing: the GPU is done with the last one. */
    release_mix();
    assets_release(s_model);
    s_model = assets_want_model(s_models[s_current], "viewer");
    s_load_start = gettime();
    s_state = VIEW_LOADING;
}

/* The asset cache loads it in the background. */
static void check_loaded(void)
{
    if (s_state != VIEW_LOADING || !assets_complete(s_model))
        return;
    s_load_ms = ticks_to_microsecs(gettime() - s_load_start) / 1000.0f;
    const Model *m = assets_model(s_model);
    s_state = m ? VIEW_SHOWN : VIEW_FAILED; /* failures are logged by the cache */
    if (m)
        log_info("viewer", "%s: %d batches, %u triangles, %u KB, loaded in %.0f ms",
                 s_models[s_current], model_batch_count(m), (unsigned)model_triangle_count(m),
                 (unsigned)(assets_bytes(s_model) / 1024), s_load_ms);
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
    check_loaded();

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
    const Model *m = shown_model();
    if (!m)
        return;
    guVector center;
    f32 radius;
    model_bounds(m, &center, &radius);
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
    s_grid_lists = s_grid_triangles = 0;
    int copies = s_grid * s_grid;
    for (int k = 0; k < s_mix_count; k++) {
        const Model *model = k == 0 ? m : assets_model(s_mix[k - 1]);
        if (!model)
            continue; /* still loading, or failed */
        for (int c = k; c < copies; c += s_mix_count) {
            Mtx at;
            guMtxTrans(at, first + spacing * (f32)(c % s_grid), first + spacing * (f32)(c / s_grid),
                       0.0f);
            model_draw(model, view, at);
            s_grid_lists += (u32)model_batch_count(model);
            s_grid_triangles += model_triangle_count(model);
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
    /* The page can draw before its first update has picked a model. */
    int shown = s_current >= 0 ? s_current : s_wanted;
    debugtext_printf(x, y, 2, k_text, "Model %d/%d", shown + 1, s_model_count);
    debugtext_draw(x, y + 20.0f, 1, k_text, s_models[shown]);
    const Model *m = shown_model();
    if (s_state == VIEW_LOADING) {
        debugtext_draw(x, y + 34.0f, 1, k_text_dim, "Loading...");
    } else if (!m) {
        debugtext_draw(x, y + 34.0f, 1, k_warn, "Couldn't load it; the log says why");
    } else {
        debugtext_printf(x, y + 34.0f, 1, k_text_dim,
                         "%d batches, %u triangles, %d textures, %u KB, %.0f ms to load",
                         model_batch_count(m), (unsigned)model_triangle_count(m),
                         model_texture_count(m), (unsigned)(assets_bytes(s_model) / 1024),
                         s_load_ms);
        int missing = assets_missing_textures(s_model);
        if (missing)
            debugtext_printf(x, y + 46.0f, 1, k_warn, "%d textures missing (drawn untextured)",
                             missing);
    }
    if (s_grid > 1 && m)
        debugtext_printf(x, y + 74.0f, 1, k_warn,
                         "Grid test: %d copies of %d models, %u draw calls, %u triangles",
                         s_grid * s_grid, s_mix_count, (unsigned)s_grid_lists,
                         (unsigned)s_grid_triangles);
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
    int mix = argc > 2 ? atoi(argv[2]) : 1;
    if (mix < 1 || mix > MAX_MIX) {
        console_printf("grid <n> <m>: m from 1 to %d models", MAX_MIX);
        return;
    }
    s_grid = n;
    release_mix();
    for (int i = 1; i < mix && s_model_count > 0; i++)
        s_mix[i - 1] = assets_want_model(s_models[(s_current + i) % s_model_count], "viewer grid");
    s_mix_count = mix;
    console_printf("drawing %d copies of %d models (the overlay counts draw calls)", n * n, mix);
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
        n = 0;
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

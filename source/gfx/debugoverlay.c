#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "core/frametime.h"
#include "core/log.h"
#include "core/settings.h"
#include "core/storage.h"
#include "gfx/debugoverlay.h"
#include "gfx/debugtext.h"
#include "gfx/draw2d.h"
#include "gfx/perfbar.h"
#include "gfx/video.h"
#include "input/input.h"
#include "scene/model.h"

#define MAX_ARENAS  8
#define GRAPH_SPACE (PERFBAR_HEIGHT + 4.0f) /* the frame-time graph and a gap */
#define LINE_CHARS  128

static const GXColor k_text = { 0xb0, 0xa0, 0x88, 0xff };
static const GXColor k_warn = { 0xff, 0x90, 0x70, 0xff };

static bool s_visible = true;

/* A page's lines for the performance corner, until the next draw. */
#define EXTRA_LINES 8
#define EXTRA_CHARS 48
static char s_extra[EXTRA_LINES][EXTRA_CHARS];
static GXColor s_extra_colors[EXTRA_LINES];
static int s_extra_count;
static u32 s_last_lists;
static f32 s_fps;
static const Arena *s_arenas[MAX_ARENAS];
static int s_arena_count;

void debugoverlay_init(void)
{
    settings_add_bool("debug.overlay", &s_visible,
                      "show the debug overlay (bottom left) and the cell page's details and help");
}

void debugoverlay_track_arena(const Arena *arena)
{
    if (s_arena_count < MAX_ARENAS)
        s_arenas[s_arena_count++] = arena;
}

u32 debugoverlay_last_lists(void)
{
    return s_last_lists;
}

bool debugoverlay_visible(void)
{
    return s_visible;
}

void debugoverlay_update(void)
{
    if (input_pressed(ACTION_DEBUG_OVERLAY)) {
        s_visible = !s_visible;
        settings_changed(); /* remember it in settings.cfg */
    }
}

static f32 kib(size_t bytes)
{
    return (f32)bytes / 1024.0f;
}

/* "Assets 8.8/18.0 MB, peak 9.1", or in KB under 1 MB, appended to buf
 * (after three spaces if apart); returns the characters added. */
static size_t arena_text(const Arena *a, char *buf, size_t size, bool apart)
{
    bool mb = a->size >= 1024 * 1024;
    f32 unit = mb ? 1.0f / 1024.0f : 1.0f;
    char name[16];
    snprintf(name, sizeof name, "%s", a->name);
    if (name[0] >= 'a' && name[0] <= 'z')
        name[0] = (char)(name[0] - 'a' + 'A');
    int n = snprintf(buf, size, "%s%s %.1f/%.*f %s, peak %.1f", apart ? "   " : "", name,
                     kib(a->used) * unit, mb ? 1 : 0, kib(a->size) * unit, mb ? "MB" : "KB",
                     kib(a->high_water) * unit);
    return n < 0 ? 0 : (size_t)n < size ? (size_t)n : size - 1;
}

void debugoverlay_log_arenas(void)
{
    for (int i = 0; i < s_arena_count; i++) {
        const Arena *a = s_arenas[i];
        log_info("memory", "arena %s: %.1f of %.0f KB in use, peak %.1f KB (%u%%)", a->name,
                 kib(a->used), kib(a->size), kib(a->high_water),
                 a->size ? (unsigned)(a->high_water * 100 / a->size) : 0u);
    }
}

f32 debugoverlay_left(void)
{
    return draw2d_left() + DEBUGOVERLAY_MARGIN_X;
}

f32 debugoverlay_right(void)
{
    return draw2d_right() - DEBUGOVERLAY_MARGIN_X;
}

f32 debugoverlay_lines(f32 x, f32 y, bool right, int count, const char *const *lines,
                       const GXColor *colors)
{
    const f32 line = debugtext_crisp_height();
    for (int i = 0; i < count; i++) {
        f32 left = right ? x - (f32)strlen(lines[i]) * debugtext_crisp_advance() : x;
        debugtext_draw_crisp(left, y, colors ? colors[i] : k_text, lines[i]);
        y += line;
    }
    return y;
}

void debugoverlay_printf(GXColor color, const char *format, ...)
{
    if (s_extra_count >= EXTRA_LINES)
        return;
    va_list args;
    va_start(args, format);
    vsnprintf(s_extra[s_extra_count], EXTRA_CHARS, format, args);
    va_end(args);
    s_extra_colors[s_extra_count++] = color;
}

void debugoverlay_draw(void)
{
    u32 lists = model_take_draw_calls(); /* every frame, so counts don't pile up */
    s_last_lists = lists;
    perfbar_record();
    if (!s_visible) {
        s_extra_count = 0;
        return;
    }

    const FrameTimes *t = frametime_get();
    /* Frames a second, smoothed over about half a second. */
    if (t->frame_ms > 0.0f) {
        f32 fps = 1000.0f / t->frame_ms;
        s_fps = s_fps > 0.0f ? s_fps + (fps - s_fps) * 0.05f : fps;
    }
    const f32 line = debugtext_crisp_height();
    const f32 bottom = UI_HEIGHT - DEBUGOVERLAY_MARGIN_Y;

    /* Bottom left: memory, an arena a line, and a warning when nothing
     * can be saved. */
    char memory[1 + MAX_ARENAS][LINE_CHARS];
    const char *left[1 + MAX_ARENAS];
    GXColor left_colors[1 + MAX_ARENAS];
    int count = 0;
    for (int i = 0; i < s_arena_count; i++) {
        arena_text(s_arenas[i], memory[count], LINE_CHARS, false);
        left_colors[count] = k_text;
        left[count] = memory[count];
        count++;
    }
    if (!storage_device()) {
        snprintf(memory[count], LINE_CHARS, "No SD or USB: nothing saved");
        left_colors[count] = k_warn;
        left[count] = memory[count];
        count++;
    }
    debugoverlay_lines(debugoverlay_left(), bottom - (f32)count * line, false, count, left,
                       left_colors);

    /* Bottom right, over the frame-time graph: what the page drew
     * (debugoverlay_printf), the draw calls, the frame times. */
    const char *right[EXTRA_LINES + 4];
    GXColor right_colors[EXTRA_LINES + 4];
    int rows = 0;
    for (int i = 0; i < s_extra_count; i++) {
        right[rows] = s_extra[i];
        right_colors[rows++] = s_extra_colors[i];
    }
    s_extra_count = 0;
    char timing[4][LINE_CHARS];
    int lines = 0;
    /* 2D draw calls (GX_Begin), plus model display lists when there are any. */
    if (lists)
        snprintf(timing[lines++], LINE_CHARS, "Draw calls %u + %u lists",
                 (unsigned)draw2d_draw_calls(), (unsigned)lists);
    else
        snprintf(timing[lines++], LINE_CHARS, "Draw calls %u", (unsigned)draw2d_draw_calls());
    snprintf(timing[lines++], LINE_CHARS, "%.0f fps%s, missed %d", s_fps,
             video_fallen_back() ? " (fail-safe)" : "", t->missed);
    snprintf(timing[lines++], LINE_CHARS, "CPU %.1f ms  GPU %.1f ms", t->cpu_ms, t->gpu_ms);
    FrameGraphStats st = framegraph_stats(perfbar_history());
    snprintf(timing[lines++], LINE_CHARS, "%.1f min  %.1f avg  %.1f max ms", st.min_ms, st.avg_ms,
             st.max_ms);
    for (int i = 0; i < lines; i++) {
        right[rows] = timing[i];
        right_colors[rows++] = t->missed && i == 1 ? k_warn : k_text;
    }
    perfbar_draw(debugoverlay_right() - perfbar_width(), bottom - PERFBAR_HEIGHT);
    debugoverlay_lines(debugoverlay_right(), bottom - GRAPH_SPACE - (f32)rows * line, true, rows,
                       right, right_colors);
}

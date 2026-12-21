#include <stdio.h>
#include <string.h>

#include "core/buildinfo.h"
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
#define LINE_HEIGHT 14.0f
#define BAR_HEIGHT  14.0f /* room for the frame-time bar */
#define LINE_CHARS  128
#define HINT_CHARS  40 /* main.c's menu hint, on top of the panel */
#define PANEL_PAD   4.0f

static const GXColor k_text = { 0xb0, 0xa0, 0x88, 0xff };
static const GXColor k_panel = { 0x00, 0x00, 0x00, 0x90 }; /* behind the text */

static bool s_visible = true;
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

/* "Assets 8.8 of 18.0 MB (peak 9.1)", or in KB under 1 MB, appended to buf
 * (after three spaces if apart); returns the characters added. */
static size_t arena_text(const Arena *a, char *buf, size_t size, bool apart)
{
    bool mb = a->size >= 1024 * 1024;
    f32 unit = mb ? 1.0f / 1024.0f : 1.0f;
    char name[16];
    snprintf(name, sizeof name, "%s", a->name);
    if (name[0] >= 'a' && name[0] <= 'z')
        name[0] = (char)(name[0] - 'a' + 'A');
    int n = snprintf(buf, size, "%s%s %.1f of %.*f %s (peak %.1f)", apart ? "   " : "", name,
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

f32 debugoverlay_draw(f32 x, f32 bottom)
{
    u32 lists = model_take_draw_calls(); /* every frame, so counts don't pile up */
    s_last_lists = lists;
    if (!s_visible)
        return bottom;

    const FrameTimes *t = frametime_get();
    /* Frames a second, smoothed over about half a second. */
    if (t->frame_ms > 0.0f) {
        f32 fps = 1000.0f / t->frame_ms;
        s_fps = s_fps > 0.0f ? s_fps + (fps - s_fps) * 0.05f : fps;
    }

    /* The lines, top to bottom; then a panel behind them all (and the
     * menu hint main.c puts on top), so they read over a bright sky. */
    char lines[3 + (MAX_ARENAS + 1) / 2][LINE_CHARS];
    int count = 0;
    const char *device = storage_device();
    snprintf(lines[count++], LINE_CHARS, "Build %s   Storage %s", buildinfo_version(),
             device ? device : "none (settings and logs aren't saved)");
    for (int i = 0; i < s_arena_count; i += 2) {
        size_t len = arena_text(s_arenas[i], lines[count], LINE_CHARS, false);
        if (i + 1 < s_arena_count)
            arena_text(s_arenas[i + 1], lines[count] + len, LINE_CHARS - len, true);
        count++;
    }
    /* 2D draw calls (GX_Begin), plus model display lists when there are any. */
    char calls[32];
    if (lists)
        snprintf(calls, sizeof calls, "%u + %u lists", (unsigned)draw2d_draw_calls(),
                 (unsigned)lists);
    else
        snprintf(calls, sizeof calls, "%u", (unsigned)draw2d_draw_calls());
    if (input_wiimote_kind() != INPUT_DEVICE_NONE)
        snprintf(lines[count++], LINE_CHARS, "Draw calls %s   Wii Remote %d reports/s", calls,
                 input_wiimote_reports_per_second());
    else
        snprintf(lines[count++], LINE_CHARS, "Draw calls %s", calls);
    snprintf(lines[count++], LINE_CHARS,
             "%.0f fps%s  CPU %.2f ms  GPU %.2f ms  worst %.2f ms  missed %d", s_fps,
             video_fallen_back() ? " (fail-safe)" : "", t->cpu_ms, t->gpu_ms, t->worst_busy_ms,
             t->missed);

    size_t widest = HINT_CHARS;
    for (int i = 0; i < count; i++)
        if (strlen(lines[i]) > widest)
            widest = strlen(lines[i]);
    f32 top = bottom - BAR_HEIGHT - (f32)count * LINE_HEIGHT;
    debugoverlay_panel(x, top - LINE_HEIGHT, (f32)widest * 8.0f, bottom - top + LINE_HEIGHT);

    perfbar_draw(x, bottom - BAR_HEIGHT);
    for (int i = 0; i < count; i++)
        debugtext_draw(x, top + (f32)i * LINE_HEIGHT, 1, k_text, lines[i]);
    return top;
}

void debugoverlay_panel(f32 x, f32 y, f32 w, f32 h)
{
    draw2d_rect(x - PANEL_PAD, y - PANEL_PAD, w + 2.0f * PANEL_PAD, h + PANEL_PAD, k_panel);
}

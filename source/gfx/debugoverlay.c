#include <stdio.h>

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

static const GXColor k_text = { 0xb0, 0xa0, 0x88, 0xff };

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

    /* Drawn bottom-up: the bar, then text lines above it. */
    f32 y = bottom - BAR_HEIGHT;
    perfbar_draw(x, y);

    const FrameTimes *t = frametime_get();
    /* Frames a second, smoothed over about half a second. */
    if (t->frame_ms > 0.0f) {
        f32 fps = 1000.0f / t->frame_ms;
        s_fps = s_fps > 0.0f ? s_fps + (fps - s_fps) * 0.05f : fps;
    }
    y -= LINE_HEIGHT;
    debugtext_printf(x, y, 1, k_text,
                     "%.0f fps%s  CPU %.2f ms  GPU %.2f ms  worst %.2f ms  missed %d", s_fps,
                     video_fallen_back() ? " (fail-safe)" : "", t->cpu_ms, t->gpu_ms,
                     t->worst_busy_ms, t->missed);

    y -= LINE_HEIGHT;
    /* 2D draw calls (GX_Begin), plus model display lists when there are any. */
    char calls[32];
    if (lists)
        snprintf(calls, sizeof calls, "%u + %u lists", (unsigned)draw2d_draw_calls(),
                 (unsigned)lists);
    else
        snprintf(calls, sizeof calls, "%u", (unsigned)draw2d_draw_calls());
    if (input_wiimote_kind() != INPUT_DEVICE_NONE)
        debugtext_printf(x, y, 1, k_text, "Draw calls %s   Wii Remote %d reports/s", calls,
                         input_wiimote_reports_per_second());
    else
        debugtext_printf(x, y, 1, k_text, "Draw calls %s", calls);

    for (int i = s_arena_count - 1; i >= 0; i--) {
        const Arena *a = s_arenas[i];
        y -= LINE_HEIGHT;
        debugtext_printf(x, y, 1, k_text, "Arena %s: %.1f of %.0f KB (peak %.1f)", a->name,
                         kib(a->used), kib(a->size), kib(a->high_water));
    }

    const char *device = storage_device();
    y -= LINE_HEIGHT;
    debugtext_printf(x, y, 1, k_text, "Build %s   Storage %s", buildinfo_version(),
                     device ? device : "none (settings and logs aren't saved)");
    return y;
}

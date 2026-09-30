#include "gfx/perfbar.h"
#include "core/frametime.h"
#include "gfx/draw2d.h"

#define PX_PER_MS  6.0f
#define BAR_MS     45.0f /* the bar's full width, in milliseconds */
#define BAR_HEIGHT 12.0f

static const GXColor k_back = { 0x14, 0x10, 0x0c, 0xff };
static const GXColor k_cpu = { 0x60, 0xa8, 0xe8, 0xff };
static const GXColor k_gpu = { 0xe8, 0x98, 0x48, 0xff };
static const GXColor k_60fps = { 0xff, 0xff, 0xff, 0xff };
static const GXColor k_30fps = { 0xe0, 0xc0, 0x80, 0xff };
static const GXColor k_worst = { 0xff, 0xff, 0xff, 0xc0 };
static const GXColor k_missed = { 0xe0, 0x40, 0x30, 0xff };

/* Width in pixels for a duration, clamped to the bar. */
static f32 ms_to_px(f32 ms)
{
    if (ms > BAR_MS)
        ms = BAR_MS;
    return ms * PX_PER_MS;
}

void perfbar_draw(f32 x, f32 y)
{
    const FrameTimes *t = frametime_get();
    const f32 width = BAR_MS * PX_PER_MS;

    draw2d_rect(x, y, width, BAR_HEIGHT, k_back);
    draw2d_rect(x, y, ms_to_px(t->cpu_ms), BAR_HEIGHT, k_cpu);
    draw2d_rect(x + ms_to_px(t->cpu_ms), y, ms_to_px(t->gpu_ms), BAR_HEIGHT, k_gpu);

    draw2d_rect(x + ms_to_px(1000.0f / 60.0f) - 1.0f, y - 3.0f, 2.0f, BAR_HEIGHT + 6.0f, k_60fps);
    draw2d_rect(x + ms_to_px(1000.0f / 30.0f) - 1.0f, y - 3.0f, 2.0f, BAR_HEIGHT + 6.0f, k_30fps);
    draw2d_rect(x + ms_to_px(t->worst_busy_ms) - 1.0f, y, 2.0f, BAR_HEIGHT, k_worst);

    if (t->missed > 0)
        draw2d_rect(x + width + 6.0f, y, BAR_HEIGHT, BAR_HEIGHT, k_missed);
}

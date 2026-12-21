#include "gfx/perfbar.h"

#include "core/frametime.h"
#include "gfx/draw2d.h"

#define COLUMN_PIXELS 2 /* framebuffer pixels a frame */

static const GXColor k_cpu = { 0x60, 0xa8, 0xe8, 0xff };
static const GXColor k_gpu = { 0xe8, 0x98, 0x48, 0xff };
static const GXColor k_60fps = { 0xff, 0xff, 0xff, 0xc0 };
static const GXColor k_30fps = { 0xe0, 0xc0, 0x80, 0xc0 };

static FrameGraph s_graph;

void perfbar_record(void)
{
    const FrameTimes *t = frametime_get();
    if (t->busy_ms <= 0.0f)
        return; /* not measured (the first frame) */
    framegraph_add(&s_graph, t->cpu_ms, t->gpu_ms);
}

const FrameGraph *perfbar_history(void)
{
    return &s_graph;
}

f32 perfbar_width(void)
{
    return (f32)(FRAMEGRAPH_FRAMES * COLUMN_PIXELS) * draw2d_pixel_width();
}

/* Height for a duration, cut off at the graph's top. */
static f32 height(f32 ms)
{
    return (ms > PERFBAR_MS ? PERFBAR_MS : ms < 0.0f ? 0.0f : ms) * PERFBAR_PER_MS;
}

void perfbar_draw(f32 x, f32 y)
{
    const f32 column = (f32)COLUMN_PIXELS * draw2d_pixel_width();
    const f32 bottom = y + PERFBAR_HEIGHT;
    x = draw2d_snap_x(x + perfbar_width()) - perfbar_width(); /* columns on the pixel grid */

    /* Two quads a frame (CPU, then GPU on top), in one draw call. */
    const FrameGraph *g = &s_graph;
    const int first = FRAMEGRAPH_FRAMES - g->count; /* newest on the right */
    if (draw2d_rects_begin(2 * g->count)) {
        for (int i = 0; i < g->count; i++) {
            f32 cx = x + (f32)(first + i) * column;
            f32 cpu = height(framegraph_cpu(g, i));
            f32 busy = height(framegraph_cpu(g, i) + framegraph_gpu(g, i));
            draw2d_rects_quad(cx, bottom - cpu, column, cpu, k_cpu);
            draw2d_rects_quad(cx, bottom - busy, column, busy - cpu, k_gpu);
        }
        draw2d_rects_end();
    }
    const f32 width = perfbar_width();
    draw2d_rect(x, bottom - height(1000.0f / 60.0f), width, 1.0f, k_60fps);
    draw2d_rect(x, bottom - height(1000.0f / 30.0f), width, 1.0f, k_30fps);
}

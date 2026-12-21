#include "core/framegraph.h"

void framegraph_add(FrameGraph *g, float cpu_ms, float gpu_ms)
{
    g->cpu_ms[g->next] = cpu_ms;
    g->gpu_ms[g->next] = gpu_ms;
    g->next = (g->next + 1) % FRAMEGRAPH_FRAMES;
    if (g->count < FRAMEGRAPH_FRAMES)
        g->count++;
}

static int slot(const FrameGraph *g, int i)
{
    return (g->next - g->count + i + FRAMEGRAPH_FRAMES) % FRAMEGRAPH_FRAMES;
}

float framegraph_cpu(const FrameGraph *g, int i)
{
    return g->cpu_ms[slot(g, i)];
}

float framegraph_gpu(const FrameGraph *g, int i)
{
    return g->gpu_ms[slot(g, i)];
}

FrameGraphStats framegraph_stats(const FrameGraph *g)
{
    FrameGraphStats s = { 0.0f, 0.0f, 0.0f };
    if (g->count == 0)
        return s;
    float sum = 0.0f;
    for (int i = 0; i < g->count; i++) {
        float busy = framegraph_cpu(g, i) + framegraph_gpu(g, i);
        if (i == 0 || busy < s.min_ms)
            s.min_ms = busy;
        if (busy > s.max_ms)
            s.max_ms = busy;
        sum += busy;
    }
    s.avg_ms = sum / (float)g->count;
    return s;
}

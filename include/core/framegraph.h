/*
 * framegraph.h - the last FRAMEGRAPH_FRAMES frames' times, for the debug
 * overlay's frame-time graph (gfx/perfbar.h), and their min, average and
 * max busy time. Plain C, no libogc (host-tested: test_framegraph.c).
 *
 * Memory: the struct only (about 1 KB), static in perfbar.c.
 */
#ifndef GUAR_CORE_FRAMEGRAPH_H
#define GUAR_CORE_FRAMEGRAPH_H

#define FRAMEGRAPH_FRAMES 120 /* two seconds at 60 fps */

typedef struct FrameGraph {
    float cpu_ms[FRAMEGRAPH_FRAMES];
    float gpu_ms[FRAMEGRAPH_FRAMES];
    int next;  /* where the next frame goes: the oldest once full */
    int count; /* frames recorded, up to FRAMEGRAPH_FRAMES */
} FrameGraph;

typedef struct FrameGraphStats {
    float min_ms, avg_ms, max_ms; /* of busy time (CPU + GPU); 0 with no frames */
} FrameGraphStats;

void framegraph_add(FrameGraph *g, float cpu_ms, float gpu_ms);

/* Frame i, oldest first (0 to count - 1). */
float framegraph_cpu(const FrameGraph *g, int i);
float framegraph_gpu(const FrameGraph *g, int i);

FrameGraphStats framegraph_stats(const FrameGraph *g);

#endif

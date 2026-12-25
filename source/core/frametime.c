#include <ogc/lwp_watchdog.h>

#include "core/frametime.h"

static f32 s_refresh_ms = 1000.0f / 60.0f;
static int s_refreshes = 1; /* a frame is meant to last this many */
static u64 s_begin, s_prev_begin, s_cpu_done;
static FrameTimes s_times;

/* Ring buffers for the window statistics. */
static f32 s_busy_history[FRAMETIME_WINDOW];
static u8 s_missed_history[FRAMETIME_WINDOW];
static int s_history_pos;

static f32 ms_between(u64 start, u64 end)
{
    return diff_usec(start, end) / 1000.0f;
}

void frametime_init(f32 refresh_hz)
{
    s_refresh_ms = 1000.0f / refresh_hz;
    s_prev_begin = 0;
}

void frametime_set_refreshes(int refreshes)
{
    s_refreshes = refreshes < 1 ? 1 : refreshes;
}

void frametime_begin(void)
{
    s_prev_begin = s_begin;
    s_begin = gettime();
}

f32 frametime_so_far(void)
{
    return ms_between(s_begin, gettime());
}

void frametime_cpu_done(void)
{
    s_cpu_done = gettime();
}

void frametime_gpu_done(void)
{
    u64 now = gettime();

    s_times.cpu_ms = ms_between(s_begin, s_cpu_done);
    s_times.gpu_ms = ms_between(s_cpu_done, now);
    s_times.busy_ms = s_times.cpu_ms + s_times.gpu_ms;
    s_times.frame_ms = s_prev_begin ? ms_between(s_prev_begin, s_begin) : s_refresh_ms;

    /* A frame counts as missed when it spanned more refreshes than it's
     * meant to. Half a refresh of slack keeps timer jitter from counting. */
    s_busy_history[s_history_pos] = s_times.busy_ms;
    s_missed_history[s_history_pos] = s_times.frame_ms > s_refresh_ms * ((f32)s_refreshes + 0.5f);
    s_history_pos = (s_history_pos + 1) % FRAMETIME_WINDOW;

    s_times.worst_busy_ms = 0.0f;
    s_times.missed = 0;
    for (int i = 0; i < FRAMETIME_WINDOW; i++) {
        if (s_busy_history[i] > s_times.worst_busy_ms)
            s_times.worst_busy_ms = s_busy_history[i];
        s_times.missed += s_missed_history[i];
    }
}

const FrameTimes *frametime_get(void)
{
    return &s_times;
}

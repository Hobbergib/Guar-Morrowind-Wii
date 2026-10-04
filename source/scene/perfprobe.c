#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <gccore.h>

#include "core/console.h"
#include "core/frametime.h"
#include "core/log.h"
#include "core/settings.h"
#include "gfx/debugoverlay.h"
#include "gfx/video.h"
#include "scene/cellview.h"
#include "scene/perfprobe.h"
#include "world/cellslots.h"

#define SETTLE_FRAMES    10 /* after a change, before measuring */
#define MEASURE_FRAMES   30
#define COUNTER_FRAMES   6         /* per GPU counter; the first after switching isn't counted */
#define GP_CLOCKS_PER_MS 243000.0f /* the GPU runs at 243 MHz */

/* The ways the view is drawn: a setting changed, then put back. */
typedef struct Variant {
    const char *label; /* up to 15 characters, for the report's columns */
    const char *key;   /* NULL: as it is */
    const char *value; /* NULL: half the current value */
} Variant;

static const Variant k_variants[] = {
    { "everything", NULL, NULL },
    { "no point lights", "render.point_lights", "0" },
    { "no lighting", "render.lighting", "0" },
    { "no textures", "render.textures", "0" },
    { "no land", "render.terrain", "0" },
    { "no objects", "render.objects", "0" },
    { "half distance", "view.distance", NULL },
};
#define VARIANT_COUNT ((int)(sizeof k_variants / sizeof k_variants[0]))

/* The GPU counters read while everything is drawn, one at a time. */
enum {
    COUNT_CLOCKS,
    COUNT_VERTICES,
    COUNT_TRANSFORM,
    COUNT_LIGHTING,
    COUNT_WAIT_OUT,
    COUNT_WAIT_IN,
    COUNT_QUADS,
    COUNTER_COUNT
};

static const u32 k_metrics[COUNTER_COUNT] = {
    [COUNT_CLOCKS] = GX_PERF0_CLOCKS,          [COUNT_VERTICES] = GX_PERF0_VERTICES,
    [COUNT_TRANSFORM] = GX_PERF0_XF_XFRM_CLKS, [COUNT_LIGHTING] = GX_PERF0_XF_LIT_CLKS,
    [COUNT_WAIT_OUT] = GX_PERF0_XF_WAIT_OUT,   [COUNT_WAIT_IN] = GX_PERF0_XF_WAIT_IN,
    [COUNT_QUADS] = GX_PERF0_QUAD_NON0CVG,
};

typedef struct Result {
    f32 cpu_ms, gpu_ms, busy_ms, worst_ms; /* sums, but the worst */
    u32 drawn, triangles, lists;           /* sums */
    int frames;
} Result;

typedef enum State { IDLE, WAITING, RUNNING } State;

static State s_state;
static int s_variant;    /* being drawn */
static int s_frame;      /* frames since it was set */
static char s_saved[16]; /* its setting's value before */
static char s_where[128];
static Result s_results[VARIANT_COUNT];

static u64 s_counter_sums[COUNTER_COUNT];
static int s_counter_frames[COUNTER_COUNT];
static u32 s_metric = GX_PERF0_NONE; /* selected in the GPU */
static int s_reading = -1;           /* the counter to read when this frame is drawn */
static int s_read = -1;              /* ...and the one that was read last frame */
static u32 s_read_value;

static void say(const char *format, ...) __attribute__((format(printf, 1, 2)));

/* A line of the report, in the log (which shows it in the console too). */
static void say(const char *format, ...)
{
    char line[160];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof line, format, args);
    va_end(args);
    log_info("perf", "%s", line);
}

/* Sets the variant's setting, remembering its value. */
static bool apply(const Variant *v)
{
    if (!v->key)
        return true;
    const Setting *setting = settings_find(v->key);
    if (!setting || (!v->value && setting->type != SETTING_FLOAT))
        return false;
    settings_format(setting, s_saved, sizeof s_saved);
    if (v->value)
        return settings_parse(setting, v->value);
    char half[16];
    snprintf(half, sizeof half, "%.0f", *(const float *)setting->value * 0.5f);
    return settings_parse(setting, half);
}

static void restore(const Variant *v)
{
    const Setting *setting = v->key ? settings_find(v->key) : NULL;
    if (setting)
        settings_parse(setting, s_saved);
}

static void select_metric(u32 metric)
{
    if (metric != s_metric) {
        GX_SetGPMetric(metric, GX_PERF1_NONE);
        s_metric = metric;
    }
}

/* Puts everything back. why: said if it didn't finish. */
static void finish(const char *why)
{
    if (s_state == RUNNING && s_variant < VARIANT_COUNT)
        restore(&k_variants[s_variant]);
    select_metric(GX_PERF0_NONE);
    s_reading = s_read = -1;
    cellview_hold_camera(false);
    s_state = IDLE;
    if (why) {
        log_info("perf", "%s", why);
        console_set_open(true);
    }
}

/* video.c, when the GPU has drawn the frame. */
static void read_counter(void)
{
    if (s_reading < 0)
        return;
    u32 value, unused; /* libogc doesn't read the second counter */
    GX_ReadGPMetric(&value, &unused);
    s_read_value = value;
    s_read = s_reading;
    s_reading = -1;
}

static void cmd_perf(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (s_state != IDLE) {
        finish("stopped (perf again starts over)");
        return;
    }
    memset(s_results, 0, sizeof s_results);
    memset(s_counter_sums, 0, sizeof s_counter_sums);
    memset(s_counter_frames, 0, sizeof s_counter_frames);
    s_state = WAITING;
    console_print("perf: starts once loading is done; hands off the controls until the console "
                  "opens again with the results (also in the log)");
    console_set_open(false); /* drawing it would count */
}

void perfprobe_init(void)
{
    console_add_command("perf", "perf              measure where the cell page's frame time goes",
                        cmd_perf);
    video_set_gpu_done_hook(read_counter);
}

static int measure_frames(void)
{
    return s_variant == 0 ? COUNTER_COUNT * COUNTER_FRAMES : MEASURE_FRAMES;
}

/* The frame that just finished, if it's one to measure. */
static void collect(void)
{
    int counter = s_read;
    s_read = -1;
    if (s_frame - 1 < SETTLE_FRAMES)
        return;
    const FrameTimes *t = frametime_get();
    const CellDrawStats *stats = cellview_draw_stats();
    Result *r = &s_results[s_variant];
    r->cpu_ms += t->cpu_ms;
    r->gpu_ms += t->gpu_ms;
    r->busy_ms += t->busy_ms;
    if (t->busy_ms > r->worst_ms)
        r->worst_ms = t->busy_ms;
    r->drawn += stats->drawn;
    r->triangles += stats->triangles;
    r->lists += debugoverlay_last_lists();
    r->frames++;
    if (counter >= 0) {
        s_counter_sums[counter] += s_read_value;
        s_counter_frames[counter]++;
    }
}

static f32 counter_average(int counter)
{
    int frames = s_counter_frames[counter];
    return frames ? (f32)s_counter_sums[counter] / (f32)frames : 0.0f;
}

static void report_counters(void)
{
    bool any = false;
    for (int c = 0; c < COUNTER_COUNT; c++)
        any |= s_counter_sums[c] != 0;
    if (!any) {
        say("GPU counters: all 0 (Dolphin doesn't emulate them)");
        return;
    }
    const GXRModeObj *mode = video_mode();
    f32 pixels = (f32)mode->fbWidth * (f32)mode->efbHeight;
    say("GPU, ms of %.1f counted: transforming %.1f, lighting %.1f,",
        counter_average(COUNT_CLOCKS) / GP_CLOCKS_PER_MS,
        counter_average(COUNT_TRANSFORM) / GP_CLOCKS_PER_MS,
        counter_average(COUNT_LIGHTING) / GP_CLOCKS_PER_MS);
    say("  waiting on pixels %.1f, for input %.1f; %.0fk vertices, overdraw %.1f",
        counter_average(COUNT_WAIT_OUT) / GP_CLOCKS_PER_MS,
        counter_average(COUNT_WAIT_IN) / GP_CLOCKS_PER_MS,
        counter_average(COUNT_VERTICES) / 1000.0f, counter_average(COUNT_QUADS) * 4.0f / pixels);
}

/* A change from everything, with noise under 0.05 ms shown as none. */
static f32 change(f32 value, f32 sum, int frames)
{
    f32 diff = value - sum / (f32)(frames ? frames : 1);
    return fabsf(diff) < 0.05f ? 0.0f : diff;
}

static void report(void)
{
    say("%s", s_where);
    say("ms a frame (budget %.1f), average (change): busy, CPU, GPU", 1000.0f / video_refresh_hz());
    const Result *base = &s_results[0];
    for (int v = 0; v < VARIANT_COUNT; v++) {
        const Result *r = &s_results[v];
        const char *label = k_variants[v].label;
        if (!r->frames) {
            say("%-15s not measured (the log says why)", label);
            continue;
        }
        f32 n = (f32)r->frames;
        f32 busy = r->busy_ms / n, cpu = r->cpu_ms / n, gpu = r->gpu_ms / n;
        if (v == 0)
            say("%-15s %5.1f         CPU %5.1f         GPU %5.1f", label, busy, cpu, gpu);
        else
            say("%-15s %5.1f (%+5.1f) CPU %5.1f (%+5.1f) GPU %5.1f (%+5.1f)", label, busy,
                change(busy, base->busy_ms, base->frames), cpu,
                change(cpu, base->cpu_ms, base->frames), gpu,
                change(gpu, base->gpu_ms, base->frames));
        say("  worst %.1f; %u objects, %uk triangles, %u lists", r->worst_ms,
            (unsigned)(r->drawn / (u32)r->frames),
            (unsigned)(r->triangles / (u32)r->frames / 1000u),
            (unsigned)(r->lists / (u32)r->frames));
    }
    report_counters();
}

/* Puts the last variant's setting back and sets the next one's. */
static void next_variant(void)
{
    restore(&k_variants[s_variant]);
    while (++s_variant < VARIANT_COUNT && !apply(&k_variants[s_variant]))
        log_warn("perf", "couldn't set %s; skipping \"%s\"", k_variants[s_variant].key,
                 k_variants[s_variant].label);
    s_frame = 0;
    if (s_variant < VARIANT_COUNT)
        return;
    report();
    finish(NULL);
    console_set_open(true);
}

/* Chooses the GPU counter for the frame about to be drawn. */
static void select_counter(void)
{
    int m = s_frame - SETTLE_FRAMES;
    s_reading = -1;
    if (s_variant != 0 || m < 0 || m >= COUNTER_COUNT * COUNTER_FRAMES) {
        select_metric(GX_PERF0_NONE);
        return;
    }
    select_metric(k_metrics[m / COUNTER_FRAMES]);
    if (m % COUNTER_FRAMES != 0) {
        GX_ClearGPMetric(); /* at once, while the GPU is idle */
        s_reading = m / COUNTER_FRAMES;
    }
}

void perfprobe_frame(void)
{
    if (s_state == IDLE)
        return;
    if (s_state == WAITING) {
        if (console_is_open() || cellslots_pending() > 0)
            return;
        cellview_where(s_where, sizeof s_where);
        cellview_hold_camera(true);
        log_info("perf", "measuring %s", s_where);
        s_state = RUNNING;
        s_variant = 0;
        s_frame = 0;
    } else {
        if (console_is_open()) {
            finish("stopped: the console was opened");
            return;
        }
        collect();
        if (s_frame == SETTLE_FRAMES + measure_frames()) {
            next_variant();
            if (s_state != RUNNING)
                return;
        }
    }
    select_counter();
    s_frame++;
}

void perfprobe_stop(void)
{
    if (s_state != IDLE)
        finish("stopped: it measures the cell page");
}

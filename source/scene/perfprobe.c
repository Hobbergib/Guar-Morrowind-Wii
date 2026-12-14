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
#include "gfx/screenshot.h"
#include "gfx/video.h"
#include "scene/cellview.h"
#include "scene/perfprobe.h"
#include "world/cellslots.h"

#define SETTLE_FRAMES    10 /* after a change, before measuring */
#define MEASURE_FRAMES   30
#define GP_CLOCKS_PER_MS 243000.0f /* the GPU runs at 243 MHz */

/* The ways the view is drawn: a setting or two changed, then put back. */
typedef struct Variant {
    const char *label; /* up to 15 characters, for the report's columns */
    const char *key;   /* NULL: as it is */
    const char *value; /* NULL: half the current value (key2's too) */
    const char *key2;  /* a second setting halved, or NULL */
} Variant;

static const Variant k_variants[] = {
    { "everything", NULL, NULL, NULL },
    { "no point lights", "render.point_lights", "0", NULL },
    { "2 point lights", "render.max_point_lights", "2", NULL },
    { "no lighting", "render.lighting", "0", NULL },
    { "no textures", "render.textures", "0", NULL },
    { "quarter pixels", "render.viewport", "0.5", NULL },
    { "no fog", "render.fog", "0", NULL },
    { "no clipping", "render.clipping", "0", NULL },
    { "no land", "render.terrain", "0", NULL },
    { "state only", "render.geometry", "0", NULL },
    { "no objects", "render.objects", "0", NULL },
    { "half distance", "view.distance", NULL, "view.short_distance" },
};
#define VARIANT_COUNT ((int)(sizeof k_variants / sizeof k_variants[0]))

/* The four counters GX_InitXfRasMetric() sets up, in GPU clocks. */
typedef struct Counters {
    u32 wait_in, wait_out, ras_busy, clocks;
} Counters;

typedef struct Result {
    f32 cpu_ms, gpu_ms, busy_ms, worst_ms; /* sums, but the worst */
    u32 drawn, triangles, lists;           /* sums */
    u64 clipped, near, far, lit; /* sums: triangles clipped (at near, far), lights x triangles */
    int frames;
    u64 wait_in, wait_out, ras_busy, clocks; /* the GPU counters' sums */
    int counted;                             /* frames they were read */
} Result;

typedef enum State { IDLE, WAITING, RUNNING } State;

static State s_state;
static int s_variant;       /* being drawn */
static int s_frame;         /* frames since it was set */
static char s_saved[2][16]; /* its settings' values before */
static char s_where[128];
static Result s_results[VARIANT_COUNT];

static bool s_reading;    /* read the counters when this frame is drawn */
static bool s_read;       /* ...and they were, for the frame that just finished */
static Counters s_before; /* at the start of the frame */
static Counters s_counts; /* the frame's */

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

/* Sets one setting to value (NULL: half), remembering its value in saved. */
static bool apply_one(const char *key, const char *value, char *saved, size_t size)
{
    const Setting *setting = settings_find(key);
    if (!setting || (!value && setting->type != SETTING_FLOAT))
        return false;
    settings_format(setting, saved, size);
    if (value)
        return settings_parse(setting, value);
    char half[16];
    snprintf(half, sizeof half, "%.0f", *(const float *)setting->value * 0.5f);
    return settings_parse(setting, half);
}

/* Sets the variant's settings, remembering their values. */
static bool apply(const Variant *v)
{
    if (!v->key)
        return true;
    if (!apply_one(v->key, v->value, s_saved[0], sizeof s_saved[0]))
        return false;
    if (v->key2 && !apply_one(v->key2, v->value, s_saved[1], sizeof s_saved[1])) {
        settings_parse(settings_find(v->key), s_saved[0]);
        return false;
    }
    return true;
}

static void restore(const Variant *v)
{
    const char *keys[2] = { v->key, v->key2 };
    for (int i = 0; i < 2; i++) {
        const Setting *setting = keys[i] ? settings_find(keys[i]) : NULL;
        if (setting)
            settings_parse(setting, s_saved[i]);
    }
}

static void read_counters(Counters *c)
{
    GX_ReadXfRasMetric(&c->wait_in, &c->wait_out, &c->ras_busy, &c->clocks);
}

/* Puts everything back. why: said if it didn't finish. The counters go on
 * counting afterwards, which costs nothing. */
static void finish(const char *why)
{
    if (s_state == RUNNING && s_variant < VARIANT_COUNT)
        restore(&k_variants[s_variant]);
    s_reading = s_read = false;
    cellview_hold_camera(false);
    s_state = IDLE;
    if (why) {
        log_info("perf", "%s", why);
        console_set_open(true);
    }
}

/* video.c, when the GPU has drawn the frame: the counters since it started
 * (unsigned differences, so wrapping doesn't matter). */
static void read_counter(void)
{
    if (!s_reading)
        return;
    Counters now;
    read_counters(&now);
    s_counts.wait_in = now.wait_in - s_before.wait_in;
    s_counts.wait_out = now.wait_out - s_before.wait_out;
    s_counts.ras_busy = now.ras_busy - s_before.ras_busy;
    s_counts.clocks = now.clocks - s_before.clocks;
    s_read = true;
    s_reading = false;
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

/* The frame that just finished, if it's one to measure. */
static void collect(void)
{
    bool counted = s_read;
    s_read = false;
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
    r->clipped += stats->clipped_triangles;
    r->near += stats->near_triangles;
    r->far += stats->far_triangles;
    r->lit += stats->lit_triangles;
    r->lists += debugoverlay_last_lists();
    r->frames++;
    if (counted) {
        r->wait_in += s_counts.wait_in;
        r->wait_out += s_counts.wait_out;
        r->ras_busy += s_counts.ras_busy;
        r->clocks += s_counts.clocks;
        r->counted++;
    }
}

/* A counter's average a frame, in ms. */
static f32 counter_ms(u64 sum, int frames)
{
    return frames ? (f32)sum / (f32)frames / GP_CLOCKS_PER_MS : 0.0f;
}

static void report_counters(void)
{
    bool any = false;
    for (int v = 0; v < VARIANT_COUNT; v++)
        any |= s_results[v].clocks != 0;
    if (!any) {
        say("GPU counters: all 0 (Dolphin doesn't emulate them)");
        return;
    }
    say("GPU counters, ms a frame: clock, raster busy, transform waiting for input, for pixels");
    for (int v = 0; v < VARIANT_COUNT; v++) {
        const Result *r = &s_results[v];
        say("%-15s %5.1f %5.1f %5.1f %5.1f", k_variants[v].label, counter_ms(r->clocks, r->counted),
            counter_ms(r->ras_busy, r->counted), counter_ms(r->wait_in, r->counted),
            counter_ms(r->wait_out, r->counted));
    }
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
    say("ms a frame (budget %.1f%s), average (change): busy, CPU, GPU",
        1000.0f * video_frame_seconds(), video_fallen_back() ? ", the 30 fps fail-safe" : "");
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
        f32 triangles = r->triangles ? (f32)r->triangles : 1.0f;
        say("  worst %.1f; %u objects, %uk triangles, %u lists; clipped %.0f%% (near %.0f, far "
            "%.0f); %.1f lights each",
            r->worst_ms, (unsigned)(r->drawn / (u32)r->frames),
            (unsigned)(r->triangles / (u32)r->frames / 1000u),
            (unsigned)(r->lists / (u32)r->frames), 100.0f * (f32)r->clipped / triangles,
            100.0f * (f32)r->near / triangles, 100.0f * (f32)r->far / triangles,
            (f32)r->lit / triangles);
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

void perfprobe_frame(void)
{
    if (s_state == IDLE)
        return;
    if (s_state == WAITING) {
        if (console_is_open() || cellslots_pending() > 0)
            return;
        cellview_where(s_where, sizeof s_where);
        cellview_hold_camera(true);
        log_info("perf", "measuring %s (%u triangles shown in the 3x3)", s_where,
                 (unsigned)cellview_3x3_triangles());
        screenshot_request(s_where); /* the view as measured, for the log */
        GX_InitXfRasMetric();        /* reaches the GPU during the first frames, which settle */
        s_state = RUNNING;
        s_variant = 0;
        s_frame = 0;
    } else {
        if (console_is_open()) {
            finish("stopped: the console was opened");
            return;
        }
        collect();
        if (s_frame == SETTLE_FRAMES + MEASURE_FRAMES) {
            next_variant();
            if (s_state != RUNNING)
                return;
        }
    }
    /* The GPU is idle: the counters now are where this frame starts. */
    s_reading = s_frame >= SETTLE_FRAMES;
    if (s_reading)
        read_counters(&s_before);
    s_frame++;
}

bool perfprobe_busy(void)
{
    return s_state != IDLE;
}

void perfprobe_stop(void)
{
    if (s_state != IDLE)
        finish("stopped: it measures the cell page");
}

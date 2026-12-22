#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/console.h"
#include "core/hitch.h"
#include "core/log.h"

#define SHOWN_PARTS 6    /* a frame's parts in a report: the slowest */
#define SHOWN_US    100u /* parts quicker than this aren't worth a mention */

static uint64_t (*s_now)(void);
static uint64_t s_mark, s_start;
static bool s_open; /* a frame is being marked */
static bool s_skip; /* ... and won't count */
static HitchFrame s_frame;
static uint32_t s_number;

/* The slowest frames, the slowest first. */
typedef struct Slowest {
    HitchFrame frames[HITCH_KEPT];
    int count;
} Slowest;

static Slowest s_look; /* since the last look */
static Slowest s_run;  /* since hitch_init() */
static uint32_t s_frames, s_over;

static float busy(const HitchFrame *f)
{
    return f->cpu_ms + f->gpu_ms;
}

static void keep(Slowest *list, const HitchFrame *f)
{
    int at = list->count;
    while (at > 0 && busy(&list->frames[at - 1]) < busy(f))
        at--;
    if (at >= HITCH_KEPT)
        return;
    int moved = (list->count < HITCH_KEPT ? list->count : HITCH_KEPT - 1) - at;
    memmove(&list->frames[at + 1], &list->frames[at], sizeof list->frames[0] * (size_t)moved);
    list->frames[at] = *f;
    if (list->count < HITCH_KEPT)
        list->count++;
}

static void add_part(HitchFrame *f, const char *name, uint32_t us)
{
    for (int i = 0; i < f->part_count; i++)
        if (f->parts[i].name == name || strcmp(f->parts[i].name, name) == 0) {
            f->parts[i].us += us;
            return;
        }
    if (f->part_count < HITCH_PARTS) {
        f->parts[f->part_count].name = name;
        f->parts[f->part_count++].us = us;
    } else {
        f->parts[HITCH_PARTS - 1].us += us; /* told apart no further */
    }
}

static int slower(const void *a, const void *b)
{
    uint32_t x = ((const HitchPart *)a)->us, y = ((const HitchPart *)b)->us;
    return (x < y) - (x > y);
}

static void report(const HitchFrame *f, void (*print)(const char *))
{
    char line[256];
    int n = snprintf(
        line, sizeof line, "%.1f ms busy (CPU %.1f, GPU %.1f), %.1f ms frame #%u:", (double)busy(f),
        (double)f->cpu_ms, (double)f->gpu_ms, (double)f->frame_ms, (unsigned)f->number);
    for (int i = 0; i < f->part_count && i < SHOWN_PARTS && n < (int)sizeof line; i++) {
        if (f->parts[i].us < SHOWN_US)
            break;
        n += snprintf(line + n, sizeof line - (size_t)n, "%s %s %.1f", i ? "," : "",
                      f->parts[i].name, (double)f->parts[i].us / 1000.0);
    }
    print(line);
}

static void print_console(const char *line)
{
    console_printf("  %s", line);
    log_quiet("hitch", "%s", line); /* the log keeps it for later */
}

static void print_log(const char *line)
{
    log_info("hitch", "%s", line);
}

static void cmd_hitches(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    uint32_t frames, over;
    hitch_counts(&frames, &over);
    HitchFrame slowest[HITCH_KEPT];
    int n = hitch_take(slowest, HITCH_KEPT, false);
    console_printf("%u frames since the last look, %u busy past their budget; the slowest, "
                   "and their slowest parts (ms):",
                   (unsigned)frames, (unsigned)over);
    log_quiet("hitch", "%u frames, %u busy past their budget", (unsigned)frames, (unsigned)over);
    for (int i = 0; i < n; i++)
        report(&slowest[i], print_console);
}

void hitch_init(uint64_t (*now_us)(void))
{
    s_now = now_us;
    s_open = s_skip = false;
    s_number = 0;
    memset(&s_look, 0, sizeof s_look);
    memset(&s_run, 0, sizeof s_run);
    s_frames = s_over = 0;
    console_add_command("hitches",
                        "hitches           the slowest frames since the last look, and where "
                        "their time went",
                        cmd_hitches);
}

void hitch_begin(float cpu_ms, float gpu_ms, float budget_ms)
{
    if (!s_now)
        return;
    uint64_t now = s_now();
    if (s_open && !s_skip) {
        HitchFrame *f = &s_frame;
        f->cpu_ms = cpu_ms;
        f->gpu_ms = gpu_ms;
        f->frame_ms = (float)(now - s_start) / 1000.0f;
        uint32_t marked = 0;
        for (int i = 0; i < f->part_count; i++)
            marked += f->parts[i].us;
        uint32_t cpu_us = (uint32_t)(cpu_ms * 1000.0f);
        if (cpu_us > marked)
            add_part(f, "other", cpu_us - marked);
        if (gpu_ms > 0.0f)
            add_part(f, "GPU wait", (uint32_t)(gpu_ms * 1000.0f));
        qsort(f->parts, (size_t)f->part_count, sizeof f->parts[0], slower);
        keep(&s_look, f);
        keep(&s_run, f);
        s_frames++;
        if (busy(f) > budget_ms)
            s_over++;
    }
    memset(&s_frame, 0, sizeof s_frame);
    s_frame.number = s_number++;
    s_mark = s_start = now;
    s_open = true;
    s_skip = false;
}

void hitch_skip(void)
{
    s_skip = true;
}

void hitch_mark(const char *part)
{
    if (!s_open)
        return;
    uint64_t now = s_now();
    add_part(&s_frame, part, (uint32_t)(now - s_mark));
    s_mark = now;
}

int hitch_take(HitchFrame *out, int max, bool whole_run)
{
    Slowest *list = whole_run ? &s_run : &s_look;
    int n = list->count < max ? list->count : max;
    memcpy(out, list->frames, sizeof out[0] * (size_t)(n > 0 ? n : 0));
    if (!whole_run) {
        memset(&s_look, 0, sizeof s_look);
        s_frames = s_over = 0;
    }
    return n;
}

void hitch_counts(uint32_t *frames, uint32_t *over)
{
    *frames = s_frames;
    *over = s_over;
}

void hitch_log(void)
{
    if (s_run.count == 0)
        return;
    log_info("hitch", "the slowest frames of the run, and their slowest parts (ms):");
    for (int i = 0; i < s_run.count && i < 4; i++)
        report(&s_run.frames[i], print_log);
}

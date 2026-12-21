#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <gccore.h>
#include <ogc/lwp_watchdog.h>

#include "core/console.h"
#include "core/log.h"
#include "core/mem2.h"
#include "core/pngwrite.h"
#include "core/storage.h"
#include "core/yuvrows.h"
#include "gfx/screenshot.h"

#define FOLDER       "screenshots"
#define BUFFER_BYTES (768u * 1024u) /* a 640 x 576 picture as the TV gets it */
#define MAX_SHOTS    999

/* The writer: below the cell and asset loaders, so streaming comes first. */
#define WRITER_PRIORITY 25
#define WRITER_IDLE_US  50000

static u8 *s_buffer;         /* the picture being written, YUV as in xfb (MEM2) */
static PngWriter *s_png;     /* its encoder (MEM2) */
static volatile u32 s_bytes; /* in s_buffer; 0: free for the next picture */
static u16 s_width, s_height;
static bool s_widescreen;
static char s_why_taken[128];
static bool s_pending;
static bool s_as_is; /* the console in it, if it's open */
static char s_why[128];
static int s_next = 1; /* the first file number to try */

/* One row at a time: the TV's, in RGB, and stretched to the shown width. */
static u8 s_tv_row[PNGWRITE_MAX_WIDTH * 3];
static u8 s_png_row[PNGWRITE_MAX_WIDTH * 3];

static lwp_t s_writer = LWP_THREAD_NULL;
static u8 s_writer_stack[16 * 1024] ATTRIBUTE_ALIGN(8);
static volatile bool s_quit;

void screenshot_request(const char *why)
{
    snprintf(s_why, sizeof s_why, "%s", why ? why : "");
    s_pending = true;
    s_as_is = false;
}

void screenshot_request_as_is(const char *why)
{
    screenshot_request(why);
    s_as_is = true;
}

bool screenshot_busy(void)
{
    return s_pending || s_bytes;
}

static void cmd_shot(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    console_print("shot: saved in guar/screenshots once the console is closed");
    console_set_open(false);
    screenshot_request("shot");
}

static bool file_out(void *ctx, const u8 *data, u32 size)
{
    bool ok = fwrite(data, 1, size, (FILE *)ctx) == size;
    usleep(1000); /* a turn for the loaders between pieces */
    return ok;
}

/* The first screenshots/shot-NNN.png that doesn't exist yet. */
static bool free_name(char *relative, size_t size, char *path, size_t path_size)
{
    struct stat st;
    for (; s_next <= MAX_SHOTS; s_next++) {
        snprintf(relative, size, FOLDER "/shot-%03d.png", s_next);
        if (!storage_path(path, path_size, relative))
            return false;
        if (stat(path, &st) != 0)
            return true;
    }
    return false;
}

static bool encode(FILE *f)
{
    u32 shown = yuvrows_shown_width(s_height, s_widescreen);
    if (shown > PNGWRITE_MAX_WIDTH)
        shown = PNGWRITE_MAX_WIDTH;
    bool ok = pngwrite_begin(s_png, shown, s_height, s_why_taken, file_out, f);
    for (u32 y = 0; ok && y < s_height; y++) {
        yuvrows_to_rgb(s_buffer + y * s_width * 2u, s_tv_row, s_width);
        yuvrows_stretch(s_tv_row, s_width, s_png_row, shown);
        ok = pngwrite_row(s_png, s_png_row);
    }
    return pngwrite_end(s_png) && ok;
}

static void write_picture(void)
{
    u64 start = gettime();
    char relative[40], path[96];
    if (!storage_make_folder(FOLDER) || !free_name(relative, sizeof relative, path, sizeof path)) {
        log_warn("screenshot", "couldn't save it (no drive, or %d pictures in guar/" FOLDER ")",
                 MAX_SHOTS);
        return;
    }
    FILE *f = fopen(path, "wb");
    bool ok = f && encode(f);
    if (f && fclose(f) != 0)
        ok = false;
    if (!ok) {
        remove(path);
        log_warn("screenshot", "couldn't write %s (is the drive full?)", relative);
        return;
    }
    s_next++;
    log_info("screenshot", "%s (saved in %.1f s): %s", relative,
             ticks_to_microsecs(gettime() - start) / 1e6f, s_why_taken);
}

static void *writer_main(void *arg)
{
    (void)arg;
    while (!s_quit) {
        if (s_bytes) {
            write_picture();
            s_bytes = 0;
        } else {
            usleep(WRITER_IDLE_US);
        }
    }
    return NULL;
}

void screenshot_init(void)
{
    console_add_command("shot", "shot              save a picture of the screen (also F12)",
                        cmd_shot);
    s_buffer = mem2_take(BUFFER_BYTES, "screenshots");
    s_png = mem2_take(sizeof(PngWriter), "screenshot encoder");
    if (s_buffer && s_png &&
        LWP_CreateThread(&s_writer, writer_main, NULL, s_writer_stack, sizeof s_writer_stack,
                         WRITER_PRIORITY) != 0) {
        log_error("screenshot", "couldn't start the writer");
        s_writer = LWP_THREAD_NULL;
    }
}

void screenshot_shutdown(void)
{
    if (s_writer == LWP_THREAD_NULL)
        return;
    s_quit = true;
    LWP_JoinThread(s_writer, NULL); /* finishes a picture it's writing */
    s_writer = LWP_THREAD_NULL;
}

void screenshot_frame_done(const void *xfb, u16 width, u16 height, bool widescreen)
{
    if (!s_pending || (console_is_open() && !s_as_is) || s_bytes)
        return; /* waits while the last picture is still being written */
    s_pending = false;
    if (s_writer == LWP_THREAD_NULL) {
        log_warn("screenshot", "not available (no room in MEM2, or no writer thread)");
        return;
    }
    u32 pixels = (u32)width * height * 2; /* 2 bytes a pixel: Y and Cb or Cr */
    if (pixels > BUFFER_BYTES || width > PNGWRITE_MAX_WIDTH) {
        log_warn("screenshot", "a %ux%u picture doesn't fit", width, height);
        return;
    }
    /* The GPU wrote the framebuffer to memory: read it through the cache,
     * after dropping any stale lines, which is much faster than uncached. */
    void *cached = MEM_K1_TO_K0(xfb);
    DCInvalidateRange(cached, pixels);
    memcpy(s_buffer, cached, pixels);
    s_width = width;
    s_height = height;
    s_widescreen = widescreen;
    snprintf(s_why_taken, sizeof s_why_taken, "%s", s_why);
    s_bytes = pixels; /* hands it to the writer */
}

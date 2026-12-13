#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <gccore.h>
#include <ogc/lwp_watchdog.h>

#include "core/console.h"
#include "core/log.h"
#include "core/mem2.h"
#include "core/storage.h"
#include "gfx/screenshot.h"

#define POOL       "logs/shots.bin"
#define SLOT_BYTES (768u * 1024u) /* a 640 x 576 picture, its header and label */
#define HEADER     16u
#define MAX_SHOTS  999

/* The writer: below the cell and asset loaders, so streaming comes first. */
#define WRITER_PRIORITY 25
#define WRITER_IDLE_US  50000
#define CHUNK_BYTES     (32u * 1024u) /* written at a time, so loaders get turns */

static u8 *s_buffer;         /* the picture being written: header, pixels, label (MEM2) */
static volatile u32 s_bytes; /* in s_buffer; 0: free for the next picture */
static char s_why_taken[128];
static bool s_pending;
static bool s_as_is; /* the console in it, if it's open */
static char s_why[128];
static int s_next = 1; /* the first loose file number to try */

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
    console_print("shot: taken once the console is closed (`make sdlog` fetches it)");
    console_set_open(false);
    screenshot_request("shot");
}

static bool write_all(FILE *f, const u8 *data, u32 size)
{
    for (u32 done = 0; done < size;) {
        u32 n = size - done < CHUNK_BYTES ? size - done : CHUNK_BYTES;
        if (fwrite(data + done, 1, n, f) != n)
            return false;
        done += n;
        usleep(1000); /* a turn for the loaders between chunks */
    }
    return true;
}

/* Into the first free slot of logs/shots.bin, which the PC makes (make
 * sdlog), so the Wii never needs to find room for a new file. -1: there's
 * no pool, 0: it's full or failed, 1: done. */
static int write_to_pool(int *slot_out)
{
    char path[96];
    if (!storage_path(path, sizeof path, POOL))
        return -1;
    FILE *f = fopen(path, "r+b");
    if (!f)
        return -1;
    int result = 0;
    if (fseek(f, 0, SEEK_END) == 0) {
        long size = ftell(f);
        int slots = size > 0 ? (int)((u32)size / SLOT_BYTES) : 0;
        for (int s = 0; s < slots; s++) {
            char magic[4];
            if (fseek(f, (long)(s * SLOT_BYTES), SEEK_SET) != 0 ||
                fread(magic, 1, sizeof magic, f) != sizeof magic)
                break;
            if (memcmp(magic, "GSHT", 4) == 0)
                continue; /* taken, not fetched yet */
            if (fseek(f, (long)(s * SLOT_BYTES), SEEK_SET) == 0 &&
                write_all(f, s_buffer, s_bytes)) {
                *slot_out = s;
                result = 1;
            }
            break;
        }
    }
    if (fclose(f) != 0)
        result = 0;
    return result;
}

/* The first logs/shot-NNN.gsh that doesn't exist yet. */
static bool free_name(char *relative, size_t size, char *path, size_t path_size)
{
    struct stat st;
    for (; s_next <= MAX_SHOTS; s_next++) {
        snprintf(relative, size, "logs/shot-%03d.gsh", s_next);
        if (!storage_path(path, path_size, relative))
            return false;
        if (stat(path, &st) != 0)
            return true;
    }
    return false;
}

/* Without the pool: a file of its own. */
static bool write_to_file(char *relative, size_t size)
{
    char path[96];
    if (!storage_make_folder("logs") || !free_name(relative, size, path, sizeof path))
        return false;
    FILE *f = fopen(path, "wb");
    bool ok = f && write_all(f, s_buffer, s_bytes);
    if (f && fclose(f) != 0)
        ok = false;
    if (!ok)
        remove(path);
    else
        s_next++;
    return ok;
}

static void write_picture(void)
{
    u64 start = gettime();
    int slot = 0;
    int pooled = write_to_pool(&slot);
    char where[40];
    if (pooled == 1) {
        snprintf(where, sizeof where, "%s, picture %d", POOL, slot + 1);
    } else if (pooled == 0) {
        log_warn("screenshot", "%s is full or failed; `make sdlog` empties it", POOL);
        return;
    } else if (!write_to_file(where, sizeof where)) {
        log_warn("screenshot", "couldn't save it (no drive, or %d pictures not fetched yet)",
                 MAX_SHOTS);
        return;
    }
    log_info("screenshot", "%s (saved in %.1f s): %s", where,
             ticks_to_microsecs(gettime() - start) / 1e6f, s_why_taken);
    if (pooled != 1)
        log_info("screenshot", "`make sdlog` once makes %s, which saves them faster", POOL);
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
    s_buffer = mem2_take(SLOT_BYTES, "screenshots");
    if (s_buffer && LWP_CreateThread(&s_writer, writer_main, NULL, s_writer_stack,
                                     sizeof s_writer_stack, WRITER_PRIORITY) != 0) {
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

static void put_u16(u8 *p, u16 v)
{
    p[0] = (u8)(v >> 8);
    p[1] = (u8)v;
}

static void put_u32(u8 *p, u32 v)
{
    put_u16(p, (u16)(v >> 16));
    put_u16(p + 2, (u16)v);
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
    u16 label = (u16)strlen(s_why);
    if (HEADER + pixels + label > SLOT_BYTES) {
        log_warn("screenshot", "a %ux%u picture doesn't fit", width, height);
        return;
    }
    u8 *h = s_buffer;
    memcpy(h, "GSHT", 4);
    put_u16(h + 4, width);
    put_u16(h + 6, height);
    put_u16(h + 8, widescreen ? 1 : 0);
    put_u16(h + 10, label);
    put_u32(h + 12, pixels);
    /* The GPU wrote the framebuffer to memory: read it through the cache,
     * after dropping any stale lines, which is much faster than uncached. */
    void *cached = MEM_K1_TO_K0(xfb);
    DCInvalidateRange(cached, pixels);
    memcpy(s_buffer + HEADER, cached, pixels);
    memcpy(s_buffer + HEADER + pixels, s_why, label);
    snprintf(s_why_taken, sizeof s_why_taken, "%s", s_why);
    s_bytes = HEADER + pixels + label; /* hands it to the writer */
}

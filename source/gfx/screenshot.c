#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <gccore.h>
#include <ogc/lwp_watchdog.h>

#include "core/console.h"
#include "core/log.h"
#include "core/storage.h"
#include "gfx/screenshot.h"

#define POOL       "logs/shots.bin"
#define SLOT_BYTES (768u * 1024u) /* a 640 x 576 picture, its header and label */
#define MAX_SHOTS  999

static bool s_pending;
static char s_why[128];
static int s_next = 1; /* the first loose file number to try */

void screenshot_request(const char *why)
{
    snprintf(s_why, sizeof s_why, "%s", why ? why : "");
    s_pending = true;
}

static void cmd_shot(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    console_print("shot: taken once the console is closed (`make sdlog` fetches it)");
    console_set_open(false);
    screenshot_request("shot");
}

void screenshot_init(void)
{
    console_add_command("shot", "shot              save a picture of the screen (also F12)",
                        cmd_shot);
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

/* Header, pixels, then the label (why it was taken). */
static bool write_shot(FILE *f, const void *xfb, u16 width, u16 height, bool widescreen)
{
    u32 bytes = (u32)width * height * 2; /* 2 bytes a pixel: Y and Cb or Cr */
    u16 label = (u16)strlen(s_why);
    u8 header[16] = { 'G', 'S', 'H', 'T' };
    put_u16(header + 4, width);
    put_u16(header + 6, height);
    put_u16(header + 8, widescreen ? 1 : 0);
    put_u16(header + 10, label);
    put_u32(header + 12, bytes);
    return fwrite(header, 1, sizeof header, f) == sizeof header &&
           fwrite(xfb, 1, bytes, f) == bytes && fwrite(s_why, 1, label, f) == label;
}

/* Into the first free slot of logs/shots.bin, which the PC makes (make
 * sdlog): overwriting a file in place needs no new clusters, which made
 * separate files take seconds each on a USB stick. -1: there's no pool,
 * 0: it's full or failed, 1: done. */
static int write_to_pool(const void *xfb, u16 width, u16 height, bool widescreen, int *slot_out)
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
                write_shot(f, xfb, width, height, widescreen)) {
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

/* Without the pool: a file of its own (slow on a USB stick). */
static bool write_to_file(const void *xfb, u16 width, u16 height, bool widescreen, char *relative,
                          size_t size)
{
    char path[96];
    if (!storage_make_folder("logs") || !free_name(relative, size, path, sizeof path))
        return false;
    FILE *f = fopen(path, "wb");
    bool ok = f && write_shot(f, xfb, width, height, widescreen);
    if (f && fclose(f) != 0)
        ok = false;
    if (!ok)
        remove(path);
    else
        s_next++;
    return ok;
}

void screenshot_frame_done(const void *xfb, u16 width, u16 height, bool widescreen)
{
    if (!s_pending || console_is_open())
        return;
    s_pending = false;
    if (16u + (u32)width * height * 2 + sizeof s_why > SLOT_BYTES) {
        log_warn("screenshot", "a %ux%u picture doesn't fit", width, height);
        return;
    }
    u64 start = gettime();
    int slot = 0;
    int pooled = write_to_pool(xfb, width, height, widescreen, &slot);
    char where[32];
    if (pooled == 1) {
        snprintf(where, sizeof where, "%s, picture %d", POOL, slot + 1);
    } else if (pooled == 0) {
        log_warn("screenshot", "%s is full or failed; `make sdlog` empties it", POOL);
        return;
    } else if (!write_to_file(xfb, width, height, widescreen, where, sizeof where)) {
        log_warn("screenshot", "couldn't save it (no drive, or %d pictures not fetched yet)",
                 MAX_SHOTS);
        return;
    }
    log_info("screenshot", "%s (%.0f ms): %s", where,
             ticks_to_microsecs(gettime() - start) / 1000.0f, s_why);
    if (pooled != 1)
        log_info("screenshot", "`make sdlog` once makes %s, which saves them much faster", POOL);
}

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <gccore.h>
#include <ogc/lwp_watchdog.h>

#include "core/console.h"
#include "core/log.h"
#include "core/storage.h"
#include "gfx/screenshot.h"

#define MAX_SHOTS 999

static bool s_pending;
static char s_why[128];
static int s_next = 1; /* the first number to try */

void screenshot_request(const char *why)
{
    snprintf(s_why, sizeof s_why, "%s", why ? why : "");
    s_pending = true;
}

static void cmd_shot(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    console_print("shot: taken once the console is closed (logs/, `make sdlog` fetches it)");
    console_set_open(false);
    screenshot_request("shot");
}

void screenshot_init(void)
{
    console_add_command("shot", "shot              save a picture of the screen (also F12)",
                        cmd_shot);
}

/* The first logs/shot-NNN.gsh that doesn't exist yet: the PC takes them off
 * the card, so a number is reused only once its picture is fetched. */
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
    if (!s_pending || console_is_open())
        return;
    s_pending = false;
    u64 start = gettime();
    char relative[32], path[96];
    if (!storage_make_folder("logs") || !free_name(relative, sizeof relative, path, sizeof path)) {
        log_warn("screenshot", "nowhere to save it (no drive, or %d pictures not fetched yet)",
                 MAX_SHOTS);
        return;
    }
    u32 bytes = (u32)width * height * 2; /* 2 bytes a pixel: Y and Cb or Cr */
    u8 header[16] = { 'G', 'S', 'H', 'T' };
    put_u16(header + 4, width);
    put_u16(header + 6, height);
    put_u16(header + 8, widescreen ? 1 : 0);
    put_u32(header + 12, bytes);
    FILE *f = fopen(path, "wb");
    bool ok = f && fwrite(header, 1, sizeof header, f) == sizeof header &&
              fwrite(xfb, 1, bytes, f) == bytes;
    if (f && fclose(f) != 0)
        ok = false;
    if (!ok) {
        log_warn("screenshot", "couldn't write %s", relative);
        remove(path);
        return;
    }
    s_next++;
    log_info("screenshot", "%s (%.0f ms): %s", relative,
             ticks_to_microsecs(gettime() - start) / 1000.0f, s_why);
}

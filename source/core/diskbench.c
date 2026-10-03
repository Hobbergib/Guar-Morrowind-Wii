#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/statvfs.h>

#include <gccore.h>
#include <ogc/disc_io.h>
#include <ogc/lwp_watchdog.h>

#include "audio/music.h"
#include "core/console.h"
#include "core/diskbench.h"
#include "core/log.h"
#include "core/storage.h"

#define BUFFER_SIZE (1024 * 1024)
#define SPREAD      (128u * 1024 * 1024) /* raw reads stay in the first 128 MB */
#define STEP        (4u * 1024 * 1024)   /* between raw reads */
#define PACK_NAME   "data/guar.pak"

typedef struct RawTest {
    u32 bytes;
    int count;
} RawTest;

static const RawTest k_raw_tests[] = {
    { 512, 32 }, { 4 * 1024, 32 }, { 32 * 1024, 24 }, { 64 * 1024, 16 }, { 256 * 1024, 8 },
};

static void report(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static void report(const char *fmt, ...)
{
    char line[160];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof line, fmt, args);
    va_end(args);
    console_print(line);
    log_info("bench", "%s", line);
}

static f32 ms_since(u64 start)
{
    return ticks_to_microsecs(gettime() - start) / 1000.0f;
}

/* 512 unless a one-sector read fills more than 512 bytes. */
static u32 sector_size(const DISC_INTERFACE *disc, u8 *buffer)
{
    memset(buffer, 0xa5, 4096);
    if (!disc->readSectors(0, 1, buffer))
        return 0;
    for (int i = 512; i < 4096; i++)
        if (buffer[i] != 0xa5)
            return 4096;
    return 512;
}

static void raw_tests(const DISC_INTERFACE *disc, u8 *buffer)
{
    u32 sector = sector_size(disc, buffer);
    if (!sector) {
        report("raw reads: the drive won't read sector 0");
        return;
    }
    report("raw reads (%u-byte sectors), each spread over the first 128 MB:", (unsigned)sector);
    int n = (int)(sizeof k_raw_tests / sizeof k_raw_tests[0]);
    for (int t = 0; t < n; t++) {
        const RawTest *test = &k_raw_tests[t];
        u32 count = test->bytes < sector ? 1 : test->bytes / sector;
        /* A different start for each size, so no read repeats another. */
        u32 offset = 1024u * 1024 + (u32)t * 512u * 1024;
        u64 start = gettime();
        int done = 0;
        for (int i = 0; i < test->count; i++) {
            u32 at = (offset + (u32)i * STEP) % SPREAD;
            if (!disc->readSectors(at / sector, count, buffer))
                break;
            done++;
        }
        f32 ms = ms_since(start);
        if (done < test->count) {
            report("  %u KB: a read failed after %d", (unsigned)(test->bytes / 1024), done);
            continue;
        }
        f32 per_read = ms / (f32)done;
        f32 mb_per_s = (f32)(count * sector) * (f32)done / (ms / 1000.0f) / (1024.0f * 1024.0f);
        report("  %6u bytes: %6.1f ms a read, %5.2f MB/s", (unsigned)(count * sector), per_read,
               mb_per_s);
    }
}

/* Through libfat and FatFs, as the game reads: the pack's middle 2 MB in
 * 64 KB reads, then 32 small reads spread over it, forward. */
static void file_tests(u8 *buffer)
{
    char path[256];
    struct statvfs vfs;
    if (storage_path(path, sizeof path, "") && statvfs(path, &vfs) == 0)
        report("cluster size %u KB", (unsigned)(vfs.f_bsize / 1024));
    FILE *f = NULL;
    if (!storage_path(path, sizeof path, PACK_NAME) || !(f = fopen(path, "rb"))) {
        report("no pack to read");
        return;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    long middle = (size / 2) & ~(long)(64 * 1024 - 1);
    const long chunk = 64 * 1024, total = 2 * 1024 * 1024;
    if (size < middle + total) {
        report("the pack is too small to measure");
        fclose(f);
        return;
    }
    fseek(f, middle, SEEK_SET);
    u64 start = gettime();
    long read = 0;
    while (read < total && fread(buffer, 1, chunk, f) == (size_t)chunk)
        read += chunk;
    f32 ms = ms_since(start);
    report("pack, 2 MB in 64 KB reads: %.0f ms, %.2f MB/s", ms,
           (f32)read / (ms / 1000.0f) / (1024.0f * 1024.0f));

    const int small = 32;
    long step = size / (small + 1);
    start = gettime();
    for (int i = 1; i <= small; i++) {
        fseek(f, step * i + 1000, SEEK_SET); /* not on a sector boundary, as a pack file */
        if (fread(buffer, 1, 4096, f) != 4096)
            break;
    }
    ms = ms_since(start);
    report("pack, 32 reads of 4 KB spread over it: %.1f ms a read", ms / small);
    fclose(f);
}

static void cmd_bench(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    const DISC_INTERFACE *disc = storage_disc();
    if (!disc) {
        console_print("no drive to measure");
        return;
    }
    u8 *buffer = memalign(32, BUFFER_SIZE);
    if (!buffer) {
        console_print("no memory for the 1 MB buffer");
        return;
    }
    music_pause_reads(true);
    report("measuring %s:", storage_device());
    raw_tests(disc, buffer);
    file_tests(buffer);
    music_pause_reads(false);
    free(buffer);
}

void diskbench_init(void)
{
    console_add_command("bench", "bench             measure the data drive (a few seconds)",
                        cmd_bench);
}

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <dvm.h>
#include <fat.h>
#include <gccore.h>
#include <ogc/usbstorage.h>
#include <sdcard/wiisd_io.h>

#include "core/arena.h"
#include "core/console.h"
#include "core/log.h"
#include "core/storage.h"

#define DATA_FOLDER  "guar"
#define PATH_MAX_LEN 256

/* libfat's sector cache, per drive: 16 pages of 64 sectors (512 KB with
 * 512-byte sectors). Big pages matter: FatFs reads a file a cluster at a
 * time, and a read smaller than a page goes through the cache, which reads
 * the whole page, so on a drive with small clusters (4 KB) the page size is
 * the real read size. 4 KB pages made cell loads a third slower on the
 * Wii. libogc's default is 4 such pages, smaller than the part of the FAT a
 * big pack's cluster chain uses (about 240 KB for 235 MB in 4 KB clusters).
 * The bench console command (core/diskbench.c) measures the drive. */
#define CACHE_PAGES            16
#define CACHE_SECTORS_PER_PAGE 64

typedef struct Device {
    const char *name;  /* shown to the player: "SD", "USB" */
    const char *mount; /* libfat volume name: "sd", "usb" */
    const DISC_INTERFACE *iface;
    bool mounted;
} Device;

static Device s_devices[] = {
    { "USB", "usb", &__io_usbstorage, false }, /* preferred: listed first */
    { "SD", "sd", &__io_wiisd, false },
};
#define DEVICE_COUNT ((int)(sizeof(s_devices) / sizeof(s_devices[0])))

static const Device *s_data; /* the device holding the data folder */

static void cmd_storage(int argc, char **argv);

const DISC_INTERFACE *storage_disc(void)
{
    return s_data ? s_data->iface : NULL;
}

static bool folder_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static bool has_data_folder(const Device *d)
{
    char path[64];
    snprintf(path, sizeof path, "%s:/" DATA_FOLDER, d->mount);
    return folder_exists(path);
}

/* Probing mounts every FAT partition: the first as "<mount>:", later ones
 * as "<mount>2:" to "<mount>4:". Only the first is used. */
static bool first_partition_mounted(const Device *d)
{
    char path[16];
    snprintf(path, sizeof path, "%s:/", d->mount);
    DIR *dir = opendir(path); /* stat() fails on a volume root (FatFs f_stat) */
    if (!dir)
        return false;
    closedir(dir);
    return true;
}

static void unmount_all(const Device *d)
{
    char name[16];
    fatUnmount(d->mount);
    for (int i = 2; i <= 4; i++) {
        snprintf(name, sizeof name, "%s%d", d->mount, i);
        fatUnmount(name); /* does nothing if it isn't mounted */
    }
}

bool storage_init(void)
{
    for (int i = 0; i < DEVICE_COUNT; i++) {
        Device *d = &s_devices[i];
        bool found =
            dvmProbeMountDiscIface(d->mount, d->iface, CACHE_PAGES, CACHE_SECTORS_PER_PAGE) != 0;
        d->mounted = found && first_partition_mounted(d);
        if (found && !d->mounted) {
            /* For example a Ventoy drive: exFAT first, then a small FAT one. */
            unmount_all(d);
            log_warn("storage", "%s: first partition isn't FAT (exFAT and NTFS can't be read)",
                     d->name);
        } else {
            log_info("storage", "%s: %s", d->name, d->mounted ? "mounted" : "not found");
        }
    }

    s_data = NULL;
    for (int i = 0; i < DEVICE_COUNT && !s_data; i++) {
        if (s_devices[i].mounted && has_data_folder(&s_devices[i]))
            s_data = &s_devices[i];
    }
    if (!s_data) {
        /* No data folder yet: make one on the SD card (where the app lives),
         * or on USB if there's no SD card. */
        for (int i = DEVICE_COUNT - 1; i >= 0 && !s_data; i--) {
            if (!s_devices[i].mounted)
                continue;
            char path[64];
            snprintf(path, sizeof path, "%s:/" DATA_FOLDER, s_devices[i].mount);
            if (mkdir(path, 0777) == 0 || folder_exists(path)) {
                s_data = &s_devices[i];
                log_info("storage", "created %s", path);
            }
        }
    }

    console_add_command("storage", "storage           show the data device and folder",
                        cmd_storage);

    if (!s_data) {
        log_warn("storage", "no SD card or USB drive to use; settings and logs won't be saved");
        return false;
    }
    log_info("storage", "data folder: %s:/" DATA_FOLDER, s_data->mount);
    return true;
}

void storage_shutdown(void)
{
    for (int i = 0; i < DEVICE_COUNT; i++) {
        if (s_devices[i].mounted)
            unmount_all(&s_devices[i]);
        s_devices[i].mounted = false;
    }
    s_data = NULL;
}

const char *storage_device(void)
{
    return s_data ? s_data->name : NULL;
}

bool storage_path(char *out, size_t size, const char *relative)
{
    if (!s_data)
        return false;
    int n = snprintf(out, size, "%s:/" DATA_FOLDER "/%s", s_data->mount, relative);
    return n > 0 && (size_t)n < size;
}

static bool read_file(const char *path, char *buf, size_t size)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return false;
    size_t len = fread(buf, 1, size - 1, f);
    /* Fits if the file ended: a file exactly size - 1 long fills the
     * buffer without reaching the end, so look for one more byte. */
    bool ok = !ferror(f) && (feof(f) || (len == size - 1 && fgetc(f) == EOF && feof(f)));
    fclose(f);
    buf[ok ? len : 0] = '\0';
    return ok;
}

bool storage_read_text(const char *relative, char *buf, size_t size)
{
    char path[PATH_MAX_LEN], tmp[PATH_MAX_LEN + 4];
    if (size == 0 || !storage_path(path, sizeof path, relative))
        return false;
    if (read_file(path, buf, size))
        return true;
    /* A save that was cut short leaves only the new copy, as .tmp. */
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    return read_file(tmp, buf, size);
}

void *storage_load(const char *relative, Arena *arena, size_t *size_out)
{
    char path[PATH_MAX_LEN];
    struct stat st;
    if (!storage_path(path, sizeof path, relative) || stat(path, &st) != 0 || st.st_size <= 0)
        return NULL;
    size_t size = (size_t)st.st_size;
    size_t mark = arena_mark(arena);
    void *data = arena_alloc(arena, size, 32);
    if (!data) {
        log_warn("storage", "%s: %u bytes don't fit in the %s arena", relative, (unsigned)size,
                 arena->name);
        return NULL;
    }
    FILE *f = fopen(path, "rb");
    bool ok = f && fread(data, 1, size, f) == size;
    if (f)
        fclose(f);
    if (!ok) {
        arena_rewind(arena, mark);
        return NULL;
    }
    DCFlushRange(data, (u32)size);
    if (size_out)
        *size_out = size;
    return data;
}

static bool write_file(const char *path, const char *mode, const void *data, size_t len)
{
    FILE *f = fopen(path, mode);
    if (!f)
        return false;
    bool ok = fwrite(data, 1, len, f) == len;
    ok = (fclose(f) == 0) && ok;
    return ok;
}

bool storage_replace(const char *from, const char *to)
{
    char from_path[PATH_MAX_LEN], to_path[PATH_MAX_LEN];
    if (!storage_path(from_path, sizeof from_path, from) ||
        !storage_path(to_path, sizeof to_path, to))
        return false;
    /* FAT can't rename over an existing file, so remove it first. */
    if (unlink(to_path) != 0 && errno != ENOENT)
        return false;
    return rename(from_path, to_path) == 0;
}

bool storage_write_safely(const char *relative, const void *data, size_t len)
{
    char tmp[PATH_MAX_LEN];
    int n = snprintf(tmp, sizeof tmp, "%s.tmp", relative);
    if (n < 0 || (size_t)n >= sizeof tmp)
        return false;
    char tmp_path[PATH_MAX_LEN];
    if (!storage_path(tmp_path, sizeof tmp_path, tmp))
        return false;
    if (!write_file(tmp_path, "wb", data, len))
        return false;
    return storage_replace(tmp, relative);
}

bool storage_append(const char *relative, const void *data, size_t len)
{
    char path[PATH_MAX_LEN];
    return storage_path(path, sizeof path, relative) && write_file(path, "ab", data, len);
}

bool storage_make_folder(const char *relative)
{
    char path[PATH_MAX_LEN];
    if (!storage_path(path, sizeof path, relative))
        return false;
    return mkdir(path, 0777) == 0 || folder_exists(path);
}

static void cmd_storage(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    for (int i = 0; i < DEVICE_COUNT; i++)
        console_printf("%-4s %s", s_devices[i].name,
                       s_devices[i].mounted ? "mounted" : "not found");
    if (s_data)
        console_printf("data folder: %s:/" DATA_FOLDER, s_data->mount);
    else
        console_print("no data folder: settings and logs aren't saved");
}

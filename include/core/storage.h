/*
 * storage.h - the SD card and USB drive (a Day one item in
 * docs/optimizations.md: all file access goes through here).
 *
 * At start-up both devices are mounted, and the one holding a "guar" folder
 * becomes the data device. If both have one, USB wins (it's usually faster).
 * If neither has one, the folder is created on the SD card, where the app
 * itself lives. Paths given to these functions are relative to that folder:
 * "settings.cfg" means "sd:/guar/settings.cfg".
 *
 * Memory: libfat allocates a sector cache per mounted device (512 KB each
 * with 512-byte sectors; see CACHE_PAGES in storage.c) on the general heap,
 * once, at start-up. Opening a
 * file allocates a small stdio buffer that's freed on close.
 *
 * Reads and writes block the calling thread. That's fine for start-up, the
 * settings file, and log flushes; streamed game data will go through a
 * loader thread when it exists (Phase 3).
 */
#ifndef GUAR_CORE_STORAGE_H
#define GUAR_CORE_STORAGE_H

#include <stdbool.h>
#include <stddef.h>

/* Mounts the devices and picks the data folder. Returns false if no device
 * could be used; the game still runs, without files. */
bool storage_init(void);

/* Unmounts, flushing anything libfat still holds. Call before exiting. */
void storage_shutdown(void);

/* "USB", "SD", or NULL when no device is in use. */
const char *storage_device(void);

/* The data drive's disc interface, for measuring it (core/diskbench.c);
 * NULL if none is mounted. */
struct DISC_INTERFACE_STRUCT;
const struct DISC_INTERFACE_STRUCT *storage_disc(void);

/* Builds "<device>:/guar/<relative>". Returns false if there's no device or
 * the path doesn't fit. */
bool storage_path(char *out, size_t size, const char *relative);

/* Reads a whole small file into buf and NUL-terminates it. Returns false if
 * it's missing, unreadable, or doesn't fit. */
bool storage_read_text(const char *relative, char *buf, size_t size);

/* Reads a whole file into the arena, 32-byte aligned and flushed from the
 * CPU cache so the GPU can read it (textures, models). Returns NULL if the
 * file is missing, unreadable, or doesn't fit; the arena is unchanged then.
 * size_out (optional) receives the file size. */
struct Arena;
void *storage_load(const char *relative, struct Arena *arena, size_t *size_out);

/* Replaces a file without risking the old copy: writes "<name>.tmp", then
 * swaps it in. If power fails in between, storage_read_text() falls back to
 * the .tmp file. */
bool storage_write_safely(const char *relative, const void *data, size_t len);

/* Appends to a file, creating it if needed. */
bool storage_append(const char *relative, const void *data, size_t len);

/* Renames a file, replacing the destination if it exists. */
bool storage_replace(const char *from, const char *to);

/* Creates a folder (and doesn't mind if it exists). */
bool storage_make_folder(const char *relative);

#endif

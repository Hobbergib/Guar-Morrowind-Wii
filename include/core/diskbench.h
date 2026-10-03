/*
 * diskbench.h - the bench console command: measures the data drive.
 *
 * Reads raw sectors in sizes from 512 bytes to 256 KB, spread over the
 * drive's first 128 MB (read only), and reports the time per read and the
 * speed; then reads part of the pack through libfat, as the game does,
 * and reports the cluster size. The cost of one read and the speed decide
 * libfat's cache pages (core/storage.c) and whether bigger clusters would
 * help. Results go to the console and the log.
 *
 * Takes a few seconds, during which the game stops; the music's file reads
 * pause (what's buffered keeps playing).
 *
 * Memory: a 1 MB buffer from the heap while it runs, freed after.
 */
#ifndef GUAR_CORE_DISKBENCH_H
#define GUAR_CORE_DISKBENCH_H

/* Registers the command. Call after storage_init(). */
void diskbench_init(void);

#endif

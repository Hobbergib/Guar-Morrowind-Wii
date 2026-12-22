/*
 * logfile.h - the log's Wii side (core/log.h): it goes to logs/guar.log in
 * the data folder, with the previous run's log kept as logs/guar.prev.log,
 * and other threads can log through a queue the main loop drains. In play a
 * thread of its own writes the file, as one write to the SD card takes
 * 30-45 ms.
 *
 * Memory: static (.bss): the 16 KB handed to the writer and its 16 KB
 * stack.
 */
#ifndef GUAR_CORE_LOGFILE_H
#define GUAR_CORE_LOGFILE_H

/* Starts the file and its writer's thread. Call after storage_init(). Does
 * nothing if there's no data device. */
void logfile_start(void);

/* Lets other threads log (log_set_threads() with a mutex): call it on the
 * main thread, before starting any other thread, and call log_drain() once
 * a frame. */
void logfile_init_threads(void);

/* Stops the writer's thread, once it has written what it was given. Before
 * storage_shutdown(). */
void logfile_shutdown(void);

#endif

/*
 * logfile.h - the log's Wii side (core/log.h): it goes to logs/guar.log in
 * the data folder, with the previous run's log kept as logs/guar.prev.log,
 * and other threads can log through a queue the main loop drains.
 */
#ifndef GUAR_CORE_LOGFILE_H
#define GUAR_CORE_LOGFILE_H

/* Call after storage_init(). Does nothing if there's no data device. */
void logfile_start(void);

/* Lets other threads log (log_set_threads() with a mutex): call it on the
 * main thread, before starting any other thread, and call log_drain() once
 * a frame. */
void logfile_init_threads(void);

#endif

/*
 * logfile.h - sends the log (core/log.h) to logs/guar.log in the data
 * folder. The previous run's log is kept as logs/guar.prev.log.
 */
#ifndef GUAR_CORE_LOGFILE_H
#define GUAR_CORE_LOGFILE_H

/* Call after storage_init(). Does nothing if there's no data device. */
void logfile_start(void);

#endif

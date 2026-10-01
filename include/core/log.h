/*
 * log.h - the engine log.
 *
 *   log_info("storage", "using %s", path);
 *
 * Each line gets a time, a level, and a category, and goes to three places:
 *   - the log file (guar/logs/guar.log on the SD card or USB drive; the
 *     previous run is kept as guar.prev.log), see core/storage.h
 *   - the debug console, so recent lines can be read on the Wii
 *   - stdout, which Dolphin shows in its log window (View > Show Log, with
 *     the OSReport category on)
 *
 * Lines collect in a 16 KB buffer in static memory (.bss), because writing a
 * line at a time is slow on an SD card. The buffer is written out on
 * warnings and errors, when it's three-quarters full, and on log_flush()
 * (called after start-up and on exit). Until a writer is set, lines wait in
 * the buffer.
 *
 * Plain C with no libogc dependency, so it can be unit-tested on a PC.
 */
#ifndef GUAR_CORE_LOG_H
#define GUAR_CORE_LOG_H

#include <stdbool.h>
#include <stddef.h>

typedef enum LogLevel {
    LOG_LEVEL_ERROR,
    LOG_LEVEL_WARN,
    LOG_LEVEL_INFO,
    LOG_LEVEL_DEBUG,
} LogLevel;

/* seconds: the clock for timestamps (NULL: no times). echo_stdout: also
 * print each line. Registers the "log.level" setting. */
void log_init(double (*seconds)(void), bool echo_stdout);

/* Where flushed text goes. Returns false if writing failed; the text is then
 * dropped, not retried. NULL keeps everything in the buffer. */
typedef bool (*LogWriter)(const char *text, size_t len);
void log_set_writer(LogWriter writer);

void log_message(LogLevel level, const char *category, const char *format, ...)
    __attribute__((format(printf, 3, 4)));

#define log_error(...) log_message(LOG_LEVEL_ERROR, __VA_ARGS__)
#define log_warn(...)  log_message(LOG_LEVEL_WARN, __VA_ARGS__)
#define log_info(...)  log_message(LOG_LEVEL_INFO, __VA_ARGS__)
#define log_debug(...) log_message(LOG_LEVEL_DEBUG, __VA_ARGS__)

void log_flush(void);

/* Bytes that didn't fit in the buffer and were lost (for tests). */
size_t log_dropped(void);

#endif

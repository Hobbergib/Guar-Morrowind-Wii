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
 * errors, when it's three-quarters full, on log_flush() (called after
 * start-up and on exit), and for warnings at the next log_drain(), at most
 * once a second. One write takes 30-45 ms on the Wii (measured), so in play
 * the text is handed to another thread to write (log_set_background());
 * only errors and log_flush() write there and then, so an error is in the
 * file even if the game stops right after it. Until a writer is set, lines
 * wait in the buffer.
 *
 * Other threads (the music reader, the cell loader) may log too: their
 * lines wait in a small queue until the main loop calls log_drain(), so the
 * buffer, the console, and the log file are only touched by the main loop
 * (see log_set_threads()). The queue holds 16 lines (about 5 KB of .bss).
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

/* Takes the text to be written by another thread, copying it: false while
 * the last is still being written (it's offered again at the next
 * log_drain()). The LogWriter above must then write what was handed over
 * before its own text. NULL: every write is made there and then. */
typedef bool (*LogBackground)(const char *text, size_t len);
void log_set_background(LogBackground background);

/* The most text a writer or background gets at once. */
#define LOG_BUFFER_SIZE (16 * 1024)

void log_message(LogLevel level, const char *category, const char *format, ...)
    __attribute__((format(printf, 3, 4)));

#define log_error(...) log_message(LOG_LEVEL_ERROR, __VA_ARGS__)
#define log_warn(...)  log_message(LOG_LEVEL_WARN, __VA_ARGS__)
#define log_info(...)  log_message(LOG_LEVEL_INFO, __VA_ARGS__)
#define log_debug(...) log_message(LOG_LEVEL_DEBUG, __VA_ARGS__)

/* An info line for the log only, not echoed to the console: for what the
 * console prints itself (the console's MWScript, script/consolescript.c). */
void log_quiet(const char *category, const char *format, ...) __attribute__((format(printf, 2, 3)));

/* Writes everything out now, on this thread. */
void log_flush(void);

/* How the log tells threads apart. on_main_thread() says whether the
 * caller is the main loop; lock() and unlock() guard the queue of other
 * threads' lines (a mutex). Not set: everything is the main loop. */
typedef struct LogThreads {
    bool (*on_main_thread)(void);
    void (*lock)(void);
    void (*unlock)(void);
} LogThreads;
void log_set_threads(const LogThreads *threads);

/* Writes out the lines other threads logged, with the times they logged
 * them, and any waiting warnings to the file (at most once a second). The
 * main loop calls it once a frame. The queue holds 16 lines; if more come
 * between drains, the rest are counted and reported. */
void log_drain(void);

/* Bytes that didn't fit in the buffer and were lost (for tests). */
size_t log_dropped(void);

#endif

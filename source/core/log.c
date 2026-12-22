#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "core/console.h"
#include "core/log.h"
#include "core/settings.h"

#define FLUSH_AT    (LOG_BUFFER_SIZE * 3 / 4)
#define MESSAGE_MAX 256
/* Warnings are written at the next log_drain(), at most this often: each
 * write opens, appends to and closes the file on the SD card, and a cell
 * arriving can bring dozens of script warnings in one frame. */
#define WARN_FLUSH_SECONDS 1.0

static char s_buffer[LOG_BUFFER_SIZE];
static size_t s_used;
static size_t s_dropped;
static LogWriter s_writer;
static LogBackground s_background;
static double (*s_seconds)(void);
static bool s_echo_stdout;
static int s_level = LOG_LEVEL_INFO; /* the most detailed level kept */
static bool s_warned;                /* a warning waits in the buffer */
static double s_flushed_at;          /* when the buffer was last written */

static const char *const k_level_names[] = { "error", "warn", "info", "debug" };

/* Lines from other threads, waiting for log_drain(). */
#define QUEUE_LINES  16
#define CATEGORY_MAX 24

typedef struct QueuedLine {
    LogLevel level;
    double seconds;
    char category[CATEGORY_MAX];
    char message[MESSAGE_MAX];
} QueuedLine;

static LogThreads s_threads;
static QueuedLine s_queue[QUEUE_LINES];
static int s_queued;
static unsigned s_queue_lost;

void log_init(double (*seconds)(void), bool echo_stdout)
{
    s_used = s_dropped = 0;
    s_writer = NULL;
    s_background = NULL;
    s_warned = false;
    s_flushed_at = 0.0;
    memset(&s_threads, 0, sizeof s_threads);
    s_queued = 0;
    s_queue_lost = 0;
    s_seconds = seconds;
    s_echo_stdout = echo_stdout;
    s_level = LOG_LEVEL_INFO;
    settings_add_int("log.level", &s_level, LOG_LEVEL_ERROR, LOG_LEVEL_DEBUG,
                     "detail kept: 0 errors, 1 +warnings, 2 +info, 3 +debug");
}

void log_set_writer(LogWriter writer)
{
    s_writer = writer;
}

void log_set_background(LogBackground background)
{
    s_background = background;
}

static void written(void)
{
    s_used = 0;
    s_warned = false;
    s_flushed_at = s_seconds ? s_seconds() : 0.0;
}

void log_flush(void)
{
    if (!s_writer || s_used == 0)
        return;
    s_writer(s_buffer, s_used); /* on failure the text is dropped, not retried */
    written();
}

/* The buffer to the file without waiting for the drive: another thread
 * writes it. While that's busy with the last, the text stays here. */
static void flush_soon(void)
{
    if (!s_background)
        log_flush();
    else if (s_used && s_background(s_buffer, s_used))
        written();
}

static void append(const char *text, size_t len)
{
    if (s_used + len > LOG_BUFFER_SIZE)
        log_flush();
    if (s_used + len > LOG_BUFFER_SIZE) { /* still no room: no writer yet */
        s_dropped += len;
        return;
    }
    memcpy(s_buffer + s_used, text, len);
    s_used += len;
}

static void emit(LogLevel level, const char *category, const char *message, double t,
                 bool to_console)
{
    char line[MESSAGE_MAX + 48];
    int len = snprintf(line, sizeof line, "%9.3f %-5s %s: %s\n", t, k_level_names[level], category,
                       message);
    if (len < 0)
        return;
    if ((size_t)len >= sizeof line)
        len = (int)sizeof line - 1;

    append(line, (size_t)len);
    if (s_echo_stdout)
        fputs(line, stdout);
    if (!to_console)
        ; /* the console printed it itself (log_quiet) */
    else if (level <= LOG_LEVEL_WARN)
        console_printf("%s %s: %s", k_level_names[level], category, message);
    else
        console_printf("%s: %s", category, message);

    if (level == LOG_LEVEL_ERROR)
        log_flush();
    else if (s_used >= FLUSH_AT)
        flush_soon();
    else if (level == LOG_LEVEL_WARN)
        s_warned = true;
}

/* A waiting warning: written now, unless the last write was under
 * WARN_FLUSH_SECONDS ago (no clock: now). */
static void flush_warnings(void)
{
    if (!s_warned)
        return;
    if (s_seconds && s_seconds() - s_flushed_at < WARN_FLUSH_SECONDS)
        return;
    flush_soon();
}

static void queue(LogLevel level, const char *category, const char *message, double t)
{
    s_threads.lock();
    if (s_queued < QUEUE_LINES) {
        QueuedLine *q = &s_queue[s_queued++];
        q->level = level;
        q->seconds = t;
        snprintf(q->category, sizeof q->category, "%s", category);
        snprintf(q->message, sizeof q->message, "%s", message);
    } else {
        s_queue_lost++;
    }
    s_threads.unlock();
}

void log_message(LogLevel level, const char *category, const char *format, ...)
{
    if ((int)level > s_level)
        return;

    char message[MESSAGE_MAX];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof message, format, args);
    va_end(args);

    double t = s_seconds ? s_seconds() : 0.0;
    if (s_threads.on_main_thread && !s_threads.on_main_thread())
        queue(level, category, message, t);
    else
        emit(level, category, message, t, true);
}

void log_quiet(const char *category, const char *format, ...)
{
    if ((int)LOG_LEVEL_INFO > s_level)
        return;
    char message[MESSAGE_MAX];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof message, format, args);
    va_end(args);
    double t = s_seconds ? s_seconds() : 0.0;
    if (s_threads.on_main_thread && !s_threads.on_main_thread())
        queue(LOG_LEVEL_INFO, category, message, t);
    else
        emit(LOG_LEVEL_INFO, category, message, t, false);
}

void log_set_threads(const LogThreads *threads)
{
    if (threads && threads->on_main_thread && threads->lock && threads->unlock)
        s_threads = *threads;
    else
        memset(&s_threads, 0, sizeof s_threads);
}

void log_drain(void)
{
    if (!s_threads.on_main_thread) {
        flush_warnings();
        return;
    }
    /* One line at a time, so the lock isn't held while writing. */
    for (;;) {
        QueuedLine line;
        unsigned lost = 0;
        s_threads.lock();
        bool have = s_queued > 0;
        if (have) {
            line = s_queue[0];
            memmove(s_queue, s_queue + 1, sizeof s_queue[0] * (size_t)(s_queued - 1));
            s_queued--;
        } else {
            lost = s_queue_lost;
            s_queue_lost = 0;
        }
        s_threads.unlock();
        if (!have) {
            if (lost)
                log_warn("log", "%u lines from other threads were lost (more than %d at once)",
                         lost, QUEUE_LINES);
            flush_warnings();
            return;
        }
        emit(line.level, line.category, line.message, line.seconds, true);
    }
}

size_t log_dropped(void)
{
    return s_dropped;
}

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "core/console.h"
#include "core/log.h"
#include "core/settings.h"

#define BUFFER_SIZE (16 * 1024)
#define FLUSH_AT    (BUFFER_SIZE * 3 / 4)
#define MESSAGE_MAX 256

static char s_buffer[BUFFER_SIZE];
static size_t s_used;
static size_t s_dropped;
static LogWriter s_writer;
static double (*s_seconds)(void);
static bool s_echo_stdout;
static int s_level = LOG_LEVEL_INFO; /* the most detailed level kept */

static const char *const k_level_names[] = { "error", "warn", "info", "debug" };

void log_init(double (*seconds)(void), bool echo_stdout)
{
    s_used = s_dropped = 0;
    s_writer = NULL;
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

void log_flush(void)
{
    if (!s_writer || s_used == 0)
        return;
    s_writer(s_buffer, s_used); /* on failure the text is dropped, not retried */
    s_used = 0;
}

static void append(const char *text, size_t len)
{
    if (s_used + len > BUFFER_SIZE)
        log_flush();
    if (s_used + len > BUFFER_SIZE) { /* still no room: no writer yet */
        s_dropped += len;
        return;
    }
    memcpy(s_buffer + s_used, text, len);
    s_used += len;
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

    char line[MESSAGE_MAX + 48];
    double t = s_seconds ? s_seconds() : 0.0;
    int len = snprintf(line, sizeof line, "%9.3f %-5s %s: %s\n", t, k_level_names[level], category,
                       message);
    if (len < 0)
        return;
    if ((size_t)len >= sizeof line)
        len = (int)sizeof line - 1;

    append(line, (size_t)len);
    if (s_echo_stdout)
        fputs(line, stdout);
    if (level <= LOG_LEVEL_WARN)
        console_printf("%s %s: %s", k_level_names[level], category, message);
    else
        console_printf("%s: %s", category, message);

    if (level <= LOG_LEVEL_WARN || s_used >= FLUSH_AT)
        log_flush();
}

size_t log_dropped(void)
{
    return s_dropped;
}

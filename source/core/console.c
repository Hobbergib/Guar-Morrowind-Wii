#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "core/console.h"
#include "core/log.h"
#include "core/settings.h"

#define OUTPUT_LINES  512                   /* lines of output kept for scrolling back */
#define HISTORY_LINES 16                    /* commands kept for the Up key */
#define INPUT_MAX     255                   /* a typed line; it scrolls sideways when longer */
#define INPUT_COLUMNS (CONSOLE_COLUMNS - 3) /* shown: room for the "] " prompt and cursor */
#define COMMANDS_MAX  64
#define ARGS_MAX      8

typedef struct Command {
    const char *name;
    const char *usage;
    ConsoleCommand run;
} Command;

static bool s_open;

/* Output, as a ring: s_output_first is the oldest of s_output_count lines. */
static char s_output[OUTPUT_LINES][CONSOLE_COLUMNS + 1];
static int s_output_first;
static int s_output_count;
static int s_scroll;         /* lines scrolled back from the newest */
static unsigned s_lines_out; /* lines ever pushed, to keep a scrolled view on its lines */
static int s_view_lines = 20;

static char s_input[INPUT_MAX + 1];
static int s_input_len;
static int s_cursor;       /* 0..s_input_len */
static int s_input_scroll; /* the first character shown */

/* History, as a ring like the output. s_history_pos is the entry shown while
 * browsing with Up/Down; s_history_count means "not browsing". */
static char s_history[HISTORY_LINES][INPUT_MAX + 1];
static int s_history_first;
static int s_history_count;
static int s_history_pos;

static Command s_commands[COMMANDS_MAX];
static int s_command_count;

/* ---- output ---- */

static void push_line(const char *text, int len)
{
    int slot;
    if (s_output_count < OUTPUT_LINES) {
        slot = (s_output_first + s_output_count++) % OUTPUT_LINES;
    } else {
        slot = s_output_first;
        s_output_first = (s_output_first + 1) % OUTPUT_LINES;
    }
    memcpy(s_output[slot], text, (size_t)len);
    s_output[slot][len] = '\0';
    s_lines_out++;
}

#define WRAP_INDENT 2 /* continuation lines start this far in */

/* Pushes one line of text, wrapping it at spaces where possible. */
static void push_wrapped(const char *text, int len)
{
    int indent = 0;
    do {
        int width = CONSOLE_COLUMNS - indent;
        int part = len;
        int skip = 0;
        if (len > width) {
            part = width;
            for (int i = width; i > width / 2; i--) {
                if (text[i] == ' ') {
                    part = i;
                    skip = 1; /* drop the space at the break */
                    break;
                }
            }
        }
        char line[CONSOLE_COLUMNS + 1];
        memset(line, ' ', (size_t)indent);
        memcpy(line + indent, text, (size_t)part);
        push_line(line, indent + part);
        text += part + skip;
        len -= part + skip;
        indent = WRAP_INDENT;
    } while (len > 0);
}

void console_print(const char *text)
{
    unsigned before = s_lines_out;
    for (;;) {
        const char *newline = strchr(text, '\n');
        int len = newline ? (int)(newline - text) : (int)strlen(text);
        push_wrapped(text, len);
        if (!newline)
            break;
        text = newline + 1;
    }
    /* Scrolled back, the view stays on the same lines as more come in:
     * the log goes on printing while someone reads back. */
    if (s_scroll > 0)
        console_scroll((int)(s_lines_out - before));
}

void console_printf(const char *format, ...)
{
    char buf[256];
    va_list args;
    va_start(args, format);
    vsnprintf(buf, sizeof buf, format, args);
    va_end(args);
    console_print(buf);
}

int console_output_count(void)
{
    return s_output_count;
}

int console_output_end(void)
{
    return s_output_count - s_scroll;
}

const char *console_output_line(int index)
{
    if (index < 0 || index >= s_output_count)
        return "";
    return s_output[(s_output_first + index) % OUTPUT_LINES];
}

const char *console_input(void)
{
    return s_input;
}

int console_cursor(void)
{
    return s_cursor;
}

const char *console_input_shown(int *length, int *cursor)
{
    /* Scrolled only as far as it takes to keep the cursor in view. */
    if (s_input_scroll > s_cursor)
        s_input_scroll = s_cursor;
    if (s_input_scroll < s_cursor - INPUT_COLUMNS)
        s_input_scroll = s_cursor - INPUT_COLUMNS;
    if (s_input_scroll > s_input_len)
        s_input_scroll = s_input_len;
    int shown = s_input_len - s_input_scroll;
    *length = shown < INPUT_COLUMNS ? shown : INPUT_COLUMNS;
    *cursor = s_cursor - s_input_scroll;
    return s_input + s_input_scroll;
}

/* ---- commands ---- */

bool console_add_command(const char *name, const char *usage, ConsoleCommand run)
{
    if (s_command_count >= COMMANDS_MAX) {
        log_warn("console", "no room for the command %s (%d commands): raise COMMANDS_MAX", name,
                 COMMANDS_MAX);
        return false;
    }
    for (int i = 0; i < s_command_count; i++) {
        if (strcasecmp(s_commands[i].name, name) == 0)
            return false;
    }
    s_commands[s_command_count++] = (Command){ name, usage, run };
    return true;
}

/* Changed settings are marked with a * so they stand out in a list. */
static void print_setting(const Setting *s)
{
    char value[32];
    settings_format(s, value, sizeof value);
    const char *mark = settings_is_default(s) ? "" : "*";
    if (s->type == SETTING_BOOL) {
        console_printf("%s%s = %s (on/off): %s", mark, s->key, value, s->help);
    } else if (s->names) {
        char names[160];
        size_t len = 0;
        names[0] = '\0';
        for (int i = 0; i <= (int)s->max && len < sizeof names; i++)
            len += (size_t)snprintf(names + len, sizeof names - len, "%s%s", i ? "/" : "",
                                    s->names[i]);
        console_printf("%s%s = %s (%s): %s", mark, s->key, value, names, s->help);
    } else if (s->type == SETTING_INT) {
        console_printf("%s%s = %s (%.0f-%.0f): %s", mark, s->key, value, s->min, s->max, s->help);
    } else {
        console_printf("%s%s = %s (%.2f-%.2f): %s", mark, s->key, value, s->min, s->max, s->help);
    }
}

static void cmd_help(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    for (int i = 0; i < s_command_count; i++)
        console_printf("%s", s_commands[i].usage);
    console_print("Up/Down: commands typed before. Scroll back: Page Up/Down,\n"
                  "Shift+Up/Down, Ctrl+Home/End (the stick, on the on-screen keys).");
}

static void cmd_get(int argc, char **argv)
{
    const char *prefix = argc > 1 ? argv[1] : "";
    size_t len = strlen(prefix);
    int shown = 0;
    for (int i = 0; i < settings_count(); i++) {
        const Setting *s = settings_at(i);
        if (strncasecmp(s->key, prefix, len) == 0) {
            print_setting(s);
            shown++;
        }
    }
    if (shown == 0)
        console_printf("no settings start with \"%s\"", prefix);
}

static void cmd_set(int argc, char **argv)
{
    if (argc != 3) {
        console_print("usage: set <key> <value>");
        return;
    }
    const Setting *s = settings_find(argv[1]);
    if (!s) {
        console_printf("no setting \"%s\" (try get)", argv[1]);
        return;
    }
    if (!settings_parse(s, argv[2])) {
        console_printf("\"%s\" isn't a valid value for %s", argv[2], s->key);
        return;
    }
    print_setting(s);
    settings_changed();
}

static void cmd_reset(int argc, char **argv)
{
    if (argc != 2) {
        console_print("usage: reset <key|all>");
        return;
    }
    if (strcasecmp(argv[1], "all") == 0) {
        for (int i = 0; i < settings_count(); i++)
            settings_reset(settings_at(i));
        console_print("all settings reset");
        settings_changed();
        return;
    }
    const Setting *s = settings_find(argv[1]);
    if (!s) {
        console_printf("no setting \"%s\" (try get)", argv[1]);
        return;
    }
    settings_reset(s);
    print_setting(s);
    settings_changed();
}

static void cmd_changed(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    int shown = 0;
    for (int i = 0; i < settings_count(); i++) {
        if (!settings_is_default(settings_at(i))) {
            print_setting(settings_at(i));
            shown++;
        }
    }
    if (shown == 0)
        console_print("every setting is at its default");
}

static void cmd_clear(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    s_output_first = s_output_count = s_scroll = 0;
}

void console_reset(void)
{
    s_open = false;
    s_output_first = s_output_count = s_scroll = 0;
    s_input[0] = '\0';
    s_input_len = s_cursor = s_input_scroll = 0;
    s_history_first = s_history_count = s_history_pos = 0;
    s_command_count = 0;

    console_add_command("help", "help              list commands", cmd_help);
    console_add_command("get", "get [prefix]      show settings, e.g. get swing", cmd_get);
    console_add_command("set", "set <key> <value> change a setting", cmd_set);
    console_add_command("reset", "reset <key|all>   restore defaults", cmd_reset);
    console_add_command("changed", "changed           show settings you've changed", cmd_changed);
    console_add_command("clear", "clear             clear the output", cmd_clear);
}

/* Splits a line into words in place. A word in double quotes may contain
 * spaces (coc "Seyda Neen, Census and Excise Office"). Returns the word
 * count. */
static int split(char *line, char **argv)
{
    int argc = 0;
    char *p = line;
    while (argc < ARGS_MAX) {
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '\0')
            break;
        if (*p == '"') {
            argv[argc++] = ++p;
            while (*p && *p != '"')
                p++;
        } else {
            argv[argc++] = p;
            while (*p && *p != ' ' && *p != '\t')
                p++;
        }
        if (*p)
            *p++ = '\0';
    }
    return argc;
}

static ConsoleFallback s_fallback;

void console_set_fallback(ConsoleFallback run)
{
    s_fallback = run;
}

/* MWScript's "set x to y", not the settings' "set key value". */
static bool script_set(int argc, char **argv)
{
    if (strcasecmp(argv[0], "set") != 0)
        return false;
    for (int i = 2; i < argc; i++)
        if (strcasecmp(argv[i], "to") == 0)
            return true;
    return false;
}

void console_run(const char *line)
{
    char buf[INPUT_MAX + 1];
    snprintf(buf, sizeof buf, "%s", line);
    char *argv[ARGS_MAX];
    int argc = split(buf, argv);
    if (argc == 0)
        return;
    if (s_fallback && script_set(argc, argv)) {
        s_fallback(line);
        return;
    }
    for (int i = 0; i < s_command_count; i++) {
        if (strcasecmp(s_commands[i].name, argv[0]) == 0) {
            s_commands[i].run(argc, argv);
            return;
        }
    }
    if (s_fallback)
        s_fallback(line);
    else
        console_printf("unknown command \"%s\" (try help)", argv[0]);
}

/* ---- input ---- */

static void set_input(const char *text)
{
    snprintf(s_input, sizeof s_input, "%s", text);
    s_input_len = s_cursor = (int)strlen(s_input);
}

static void insert_char(char c)
{
    if (s_input_len >= INPUT_MAX)
        return;
    memmove(s_input + s_cursor + 1, s_input + s_cursor, (size_t)(s_input_len - s_cursor + 1));
    s_input[s_cursor++] = c;
    s_input_len++;
}

/* Removes the character at index 'at' (0..len-1). */
static void remove_char(int at)
{
    memmove(s_input + at, s_input + at + 1, (size_t)(s_input_len - at));
    s_input_len--;
}

static void add_history(const char *line)
{
    int last = (s_history_first + s_history_count - 1) % HISTORY_LINES;
    if (s_history_count > 0 && strcmp(s_history[last], line) == 0)
        return; /* don't repeat the same command */
    int slot;
    if (s_history_count < HISTORY_LINES) {
        slot = (s_history_first + s_history_count++) % HISTORY_LINES;
    } else {
        slot = s_history_first;
        s_history_first = (s_history_first + 1) % HISTORY_LINES;
    }
    snprintf(s_history[slot], sizeof s_history[slot], "%s", line);
}

static void browse_history(int step)
{
    int pos = s_history_pos + step;
    if (pos < 0 || pos > s_history_count)
        return;
    s_history_pos = pos;
    if (pos == s_history_count)
        set_input("");
    else
        set_input(s_history[(s_history_first + pos) % HISTORY_LINES]);
}

void console_scroll(int lines)
{
    int max = s_output_count - s_view_lines;
    s_scroll += lines;
    if (s_scroll > max)
        s_scroll = max;
    if (s_scroll < 0)
        s_scroll = 0;
}

void console_set_view_lines(int lines)
{
    s_view_lines = lines > 1 ? lines : 1;
    console_scroll(0);
}

/* A page: the view less two lines, so a little of what was shown stays. */
static int page_lines(void)
{
    return s_view_lines > 3 ? s_view_lines - 2 : 1;
}

void console_key(int key)
{
    switch (key) {
    case CONSOLE_KEY_ENTER: {
        char line[INPUT_MAX + 1];
        snprintf(line, sizeof line, "%s", s_input);
        set_input("");
        s_scroll = 0; /* to see what it prints */
        console_printf("] %s", line);
        if (line[0] != '\0')
            add_history(line);
        s_history_pos = s_history_count;
        console_run(line);
        return;
    }
    case CONSOLE_KEY_BACKSPACE:
        if (s_cursor > 0)
            remove_char(--s_cursor);
        return;
    case CONSOLE_KEY_DELETE:
        if (s_cursor < s_input_len)
            remove_char(s_cursor);
        return;
    case CONSOLE_KEY_LEFT:
        if (s_cursor > 0)
            s_cursor--;
        return;
    case CONSOLE_KEY_RIGHT:
        if (s_cursor < s_input_len)
            s_cursor++;
        return;
    case CONSOLE_KEY_HOME: s_cursor = 0; return;
    case CONSOLE_KEY_END: s_cursor = s_input_len; return;
    case CONSOLE_KEY_ESCAPE: s_open = false; return;
    case CONSOLE_KEY_UP: browse_history(-1); return;
    case CONSOLE_KEY_DOWN: browse_history(1); return;
    case CONSOLE_KEY_PAGE_UP: console_scroll(page_lines()); return;
    case CONSOLE_KEY_PAGE_DOWN: console_scroll(-page_lines()); return;
    case CONSOLE_KEY_SCROLL_UP: console_scroll(1); return;
    case CONSOLE_KEY_SCROLL_DOWN: console_scroll(-1); return;
    case CONSOLE_KEY_SCROLL_TOP: console_scroll(OUTPUT_LINES); return;
    case CONSOLE_KEY_SCROLL_BOTTOM: s_scroll = 0; return;
    default: break;
    }
    if (key >= 0x20 && key < 0x7f)
        insert_char((char)key);
}

bool console_is_open(void)
{
    return s_open;
}

void console_set_open(bool open)
{
    s_open = open;
    if (open)
        s_history_pos = s_history_count;
}

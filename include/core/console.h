/*
 * console.h - the debug console: a command line drawn over the game.
 *
 * Open it with the ` key (or F1) on a USB keyboard. Built-in commands:
 *
 *   help              list commands
 *   get [prefix]      show settings and their ranges ("get swing")
 *   set <key> <value> change a setting ("set swing.start_g 1.5")
 *   reset <key|all>   put settings back to their defaults
 *   changed           show settings that differ from their defaults
 *   clear             clear the output
 *
 * Other modules add their own commands with console_add_command(). Later
 * (Phase 7) MWScript console commands such as coc and tgm come through here
 * too.
 *
 * Up and Down go through the commands typed before. The output (what
 * commands print, and the log) is kept for scrolling back: Page Up and Page
 * Down, Shift with Up and Down a line at a time, Ctrl with Home and End to
 * the oldest and newest (input/keyboard.c), or the stick with the on-screen
 * keyboard (ui/consolepad.c). Scrolled back, the view stays on its lines
 * while more output comes in (the log goes on printing), until a command is
 * run.
 *
 * This file knows nothing about keyboards or drawing: input/keyboard.c feeds
 * it keys and gfx/consoleview.c draws it. Plain C with no libogc dependency,
 * so it can be unit-tested on a PC (see tests/host/). All its memory is
 * static (.bss, in MEM1): about 41 KB of output and history lines.
 */
#ifndef GUAR_CORE_CONSOLE_H
#define GUAR_CORE_CONSOLE_H

#include <stdbool.h>

#define CONSOLE_COLUMNS 72 /* characters per line (fits the TV-safe area); longer output wraps */

/* Keys besides printable ASCII, which console_key() inserts as typed. */
enum {
    CONSOLE_KEY_BACKSPACE = 8,
    CONSOLE_KEY_ENTER = 13,
    CONSOLE_KEY_ESCAPE = 27,
    CONSOLE_KEY_UP = 0x100, /* previous command from the history */
    CONSOLE_KEY_DOWN,       /* next command from the history */
    CONSOLE_KEY_PAGE_UP,    /* scroll the output back a page */
    CONSOLE_KEY_PAGE_DOWN,  /* scroll the output forward a page */
    CONSOLE_KEY_LEFT,       /* move the cursor in the command line */
    CONSOLE_KEY_RIGHT,
    CONSOLE_KEY_HOME,
    CONSOLE_KEY_END,
    CONSOLE_KEY_DELETE,        /* delete the character under the cursor */
    CONSOLE_KEY_SCROLL_UP,     /* scroll the output back a line */
    CONSOLE_KEY_SCROLL_DOWN,   /* scroll the output forward a line */
    CONSOLE_KEY_SCROLL_TOP,    /* scroll back to the oldest line kept */
    CONSOLE_KEY_SCROLL_BOTTOM, /* scroll forward to the newest line */
};

typedef void (*ConsoleCommand)(int argc, char **argv);

/* Clears everything and registers the built-in commands. Call at startup.
 * (Not console_init: libogc's <ogc/console.h> defines that as a macro.) */
void console_reset(void);

/* Returns false if the name is taken or the command table is full. */
bool console_add_command(const char *name, const char *usage, ConsoleCommand run);

/* What runs a line no command takes, and "set ... to ...": MWScript
 * (script/consolescript.h); without one, it's an unknown command. */
typedef void (*ConsoleFallback)(const char *line);
void console_set_fallback(ConsoleFallback run);

bool console_is_open(void);
void console_set_open(bool open);

/* One key from the keyboard; see the enum above. */
void console_key(int key);

/* Scrolls the output back (lines > 0) or forward, within what's kept. */
void console_scroll(int lines);

/* How many output lines the view shows (20 at the start): scrolling back
 * stops with the oldest line at its top, and a page is two less. */
void console_set_view_lines(int lines);

/* Runs a command line as if it had been typed. */
void console_run(const char *line);

void console_print(const char *text);
void console_printf(const char *format, ...) __attribute__((format(printf, 1, 2)));

/* For drawing. Output line 0 is the oldest kept; the view shows the lines
 * ending at console_output_end() (less than the count while scrolled back). */
int console_output_count(void);
int console_output_end(void);
const char *console_output_line(int index);
const char *console_input(void);
int console_cursor(void); /* cursor position within console_input() */

/* The part of the input line the view has room for (CONSOLE_COLUMNS - 3
 * characters: it scrolls sideways to keep the cursor in view): its length,
 * and the cursor's position within it. */
const char *console_input_shown(int *length, int *cursor);

#endif

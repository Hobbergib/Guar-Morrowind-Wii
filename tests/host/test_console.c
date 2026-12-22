/*
 * test_console.c - the settings registry and the debug console.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/console.h"
#include "core/settings.h"

static int s_failures;

#define CHECK(cond, ...)                                  \
    do {                                                  \
        if (!(cond)) {                                    \
            s_failures++;                                 \
            printf("  FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                          \
            printf("\n");                                 \
        }                                                 \
    } while (0)

static float s_speed = 1.5f;
static int s_frames = 10;
static bool s_enabled = true;

static void setup(void)
{
    s_speed = 1.5f;
    s_frames = 10;
    s_enabled = true;
    settings_clear();
    settings_add_float("test.speed", &s_speed, 0.5f, 3.0f, "a speed");
    settings_add_int("test.frames", &s_frames, 1, 60, "a frame count");
    settings_add_bool("other.enabled", &s_enabled, "a switch");
    console_reset();
}

static const char *last_output(void)
{
    return console_output_line(console_output_count() - 1);
}

static void type(const char *text)
{
    for (const char *p = text; *p; p++)
        console_key((unsigned char)*p);
}

static void test_registry(void)
{
    setup();
    CHECK(settings_count() == 3, "3 settings registered, got %d", settings_count());
    CHECK(!settings_add_float("test.speed", &s_speed, 0, 1, ""), "duplicate key accepted");
    CHECK(settings_find("TEST.SPEED") != NULL, "lookup should ignore case");
    CHECK(settings_find("test.nothing") == NULL, "unknown key found");

    const Setting *speed = settings_find("test.speed");
    CHECK(settings_parse(speed, "2.25") && s_speed == 2.25f, "set float (%.2f)", s_speed);
    CHECK(settings_parse(speed, "99") && s_speed == 3.0f, "float clamps to max (%.2f)", s_speed);
    CHECK(!settings_parse(speed, "fast") && s_speed == 3.0f, "bad text should be rejected");
    CHECK(!settings_parse(speed, "nan") && s_speed == 3.0f, "nan should be rejected");
    settings_reset(speed);
    CHECK(s_speed == 1.5f, "reset restores the registered value (%.2f)", s_speed);

    const Setting *frames = settings_find("test.frames");
    CHECK(settings_parse(frames, "12.6") && s_frames == 13, "int rounds (%d)", s_frames);
    CHECK(settings_parse(frames, "-5") && s_frames == 1, "int clamps to min (%d)", s_frames);

    const Setting *enabled = settings_find("other.enabled");
    CHECK(settings_parse(enabled, "off") && !s_enabled, "bool off");
    CHECK(settings_parse(enabled, "TRUE") && s_enabled, "bool true");
    CHECK(!settings_parse(enabled, "maybe"), "bad bool should be rejected");

    char buf[32];
    settings_format(speed, buf, sizeof buf);
    CHECK(strcmp(buf, "1.50") == 0, "format float: %s", buf);
    settings_format(enabled, buf, sizeof buf);
    CHECK(strcmp(buf, "on") == 0, "format bool: %s", buf);
}

/* Steps for the settings menu. */
static void test_step(void)
{
    static int volume = 50, lights = 3, width = 640;
    static float distance = 4096.0f, smoothing = 0.5f;
    static bool flag = true;
    settings_clear();
    settings_add_int("t.volume", &volume, 0, 100, "");
    settings_add_int("t.lights", &lights, 0, 7, "");
    settings_add_int("t.width", &width, 640, 720, "");
    settings_add_float("t.distance", &distance, 1024.0f, 16384.0f, "");
    settings_add_float("t.smoothing", &smoothing, 0.0f, 1.0f, "");
    settings_add_bool("t.flag", &flag, "");
    CHECK(settings_step_size(settings_find("t.volume")) == 5.0f, "volume steps by 5");
    CHECK(settings_step_size(settings_find("t.lights")) == 1.0f, "a small int steps by 1");
    CHECK(settings_step_size(settings_find("t.width")) == 2.0f, "80 / 20: steps by 2");
    CHECK(settings_step_size(settings_find("t.distance")) == 500.0f, "distance steps by 500");
    CHECK(fabsf(settings_step_size(settings_find("t.smoothing")) - 0.05f) < 1e-6f,
          "0..1 steps by 0.05 (%f)", settings_step_size(settings_find("t.smoothing")));
    CHECK(settings_step(settings_find("t.volume"), 1) && volume == 55, "up (%d)", volume);
    CHECK(settings_step(settings_find("t.volume"), -1) && volume == 50, "down (%d)", volume);
    volume = 98;
    CHECK(settings_step(settings_find("t.volume"), 1) && volume == 100, "clamped (%d)", volume);
    CHECK(!settings_step(settings_find("t.volume"), 1) && volume == 100, "at the top: no change");
    CHECK(settings_step(settings_find("t.flag"), 1) && !flag, "a bool toggles");
    CHECK(settings_step(settings_find("t.flag"), -1) && flag, "either way");
    CHECK(settings_step(settings_find("t.distance"), -1) && distance == 3596.0f, "float down");
}

static void test_registry_full(void)
{
    static float values[SETTINGS_MAX + 1];
    static char keys[SETTINGS_MAX + 1][16];
    settings_clear();
    int added = 0;
    for (int i = 0; i <= SETTINGS_MAX; i++) {
        snprintf(keys[i], sizeof keys[i], "k.%d", i);
        added += settings_add_float(keys[i], &values[i], 0, 1, "");
    }
    CHECK(added == SETTINGS_MAX, "a full table should refuse more (%d added)", added);
}

static void test_set_and_get(void)
{
    setup();
    console_run("set test.speed 2");
    CHECK(s_speed == 2.0f, "set command changed nothing (%.2f)", s_speed);
    CHECK(strstr(last_output(), "test.speed = 2.00") != NULL, "set echoes: %s", last_output());

    console_run("set test.speed");
    CHECK(strstr(last_output(), "usage") != NULL, "missing value: %s", last_output());
    console_run("set nothing 1");
    CHECK(strstr(last_output(), "no setting") != NULL, "unknown key: %s", last_output());
    console_run("set test.speed quick");
    CHECK(strstr(last_output(), "isn't a valid value") != NULL, "bad value: %s", last_output());
    CHECK(s_speed == 2.0f, "a bad value changed the setting (%.2f)", s_speed);

    int before = console_output_count();
    console_run("get test");
    CHECK(console_output_count() - before == 2, "get test should list 2 settings, listed %d",
          console_output_count() - before);
    console_run("get zzz");
    CHECK(strstr(last_output(), "no settings") != NULL, "get with no match: %s", last_output());

    console_run("reset all");
    CHECK(s_speed == 1.5f, "reset all (%.2f)", s_speed);

    console_run("dance");
    CHECK(strstr(last_output(), "unknown command") != NULL, "unknown: %s", last_output());
    console_run("   ");
    CHECK(strstr(last_output(), "unknown command") != NULL, "blank lines print nothing");
}

static char s_fallen[128]; /* the last line given to the fallback */

static void fallback(const char *line)
{
    snprintf(s_fallen, sizeof s_fallen, "%s", line);
}

/* Lines no command takes go to the fallback (MWScript), and so does
 * "set ... to ...", which isn't the settings' set. */
static void test_fallback(void)
{
    setup();
    console_set_fallback(fallback);
    console_run("player->GetPos x");
    CHECK(strcmp(s_fallen, "player->GetPos x") == 0, "fallback: %s", s_fallen);
    console_run("set GameHour to 12");
    CHECK(strcmp(s_fallen, "set GameHour to 12") == 0, "set ... to: %s", s_fallen);
    s_fallen[0] = '\0';
    console_run("set test.speed 3");
    CHECK(s_fallen[0] == '\0' && s_speed == 3.0f, "settings' set (%.2f)", s_speed);
    console_run("SET test.speed to"); /* a "to" after the name makes it MWScript's */
    CHECK(strcmp(s_fallen, "SET test.speed to") == 0, "set with to: %s", s_fallen);
    console_set_fallback(NULL);
    console_run("dance");
    CHECK(strstr(last_output(), "unknown command") != NULL, "no fallback: %s", last_output());
}

static void test_typing_and_history(void)
{
    setup();
    console_set_open(true);
    type("set test.frames 20");
    CHECK(strcmp(console_input(), "set test.frames 20") == 0, "input: %s", console_input());
    console_key(CONSOLE_KEY_BACKSPACE);
    console_key('5');
    console_key(CONSOLE_KEY_ENTER);
    CHECK(s_frames == 25, "typed command ran (%d)", s_frames);
    CHECK(console_input()[0] == '\0', "input should clear after Enter");

    type("get other");
    console_key(CONSOLE_KEY_ENTER);
    console_key(CONSOLE_KEY_UP);
    CHECK(strcmp(console_input(), "get other") == 0, "up recalls last: %s", console_input());
    console_key(CONSOLE_KEY_UP);
    CHECK(strcmp(console_input(), "set test.frames 25") == 0, "up again: %s", console_input());
    console_key(CONSOLE_KEY_UP);
    CHECK(strcmp(console_input(), "set test.frames 25") == 0, "stops at oldest");
    console_key(CONSOLE_KEY_DOWN);
    console_key(CONSOLE_KEY_DOWN);
    CHECK(console_input()[0] == '\0', "down past newest gives an empty line");

    console_key(CONSOLE_KEY_ESCAPE);
    CHECK(!console_is_open(), "escape closes the console");
}

static void test_cursor_editing(void)
{
    setup();
    type("set test.frames 9");
    console_key(CONSOLE_KEY_LEFT);
    console_key('1'); /* "set test.frames 19" */
    CHECK(strcmp(console_input(), "set test.frames 19") == 0, "insert: %s", console_input());
    console_key(CONSOLE_KEY_HOME);
    CHECK(console_cursor() == 0, "home: %d", console_cursor());
    console_key(CONSOLE_KEY_DELETE);
    console_key(CONSOLE_KEY_DELETE);
    console_key(CONSOLE_KEY_DELETE);
    type("SET");
    CHECK(strcmp(console_input(), "SET test.frames 19") == 0, "delete and retype: %s",
          console_input());
    console_key(CONSOLE_KEY_END);
    console_key(CONSOLE_KEY_RIGHT); /* already at the end */
    console_key(CONSOLE_KEY_BACKSPACE);
    console_key('2');
    CHECK(strcmp(console_input(), "SET test.frames 12") == 0, "backspace at end: %s",
          console_input());
    console_key(CONSOLE_KEY_HOME);
    console_key(CONSOLE_KEY_BACKSPACE); /* nothing before the cursor */
    console_key(CONSOLE_KEY_LEFT);
    CHECK(console_cursor() == 0, "cursor stays at 0: %d", console_cursor());
    console_key(CONSOLE_KEY_ENTER);
    CHECK(s_frames == 12, "edited command ran (%d)", s_frames);

    console_key(CONSOLE_KEY_UP);
    CHECK(console_cursor() == (int)strlen(console_input()), "recalled command puts the cursor at "
                                                            "the end");
}

static void test_changed(void)
{
    setup();
    console_run("changed");
    CHECK(strstr(last_output(), "default") != NULL, "nothing changed yet: %s", last_output());
    console_run("set test.speed 2");
    int before = console_output_count();
    console_run("changed");
    CHECK(console_output_count() - before == 1, "one setting changed, listed %d",
          console_output_count() - before);
    CHECK(last_output()[0] == '*', "changed settings are marked: %s", last_output());
}

static int s_warnings;
static int s_last_warning_line;

static void count_warning(int line, const char *message)
{
    (void)message;
    s_warnings++;
    s_last_warning_line = line;
}

static int s_saves;
static void count_save(void)
{
    s_saves++;
}

static void test_settings_file(void)
{
    setup();
    char buf[1024];
    size_t len = settings_write_text(buf, sizeof buf);
    CHECK(len > 0 && strstr(buf, "test.speed") == NULL, "defaults aren't written:\n%s", buf);

    s_speed = 2.25f;
    s_enabled = false;
    len = settings_write_text(buf, sizeof buf);
    CHECK(strstr(buf, "test.speed = 2.25\n") != NULL, "changed float written:\n%s", buf);
    CHECK(strstr(buf, "other.enabled = off\n") != NULL, "changed bool written:\n%s", buf);
    CHECK(strstr(buf, "test.frames") == NULL, "unchanged int not written");
    CHECK(settings_write_text(buf, 40) == 0, "too small a buffer should fail");

    /* Read it back into fresh defaults. */
    len = settings_write_text(buf, sizeof buf);
    setup();
    s_warnings = 0;
    CHECK(settings_read_text(buf, count_warning) == 2, "two settings applied");
    CHECK(s_speed == 2.25f && !s_enabled, "values round-trip (%.2f, %d)", s_speed, s_enabled);
    CHECK(s_warnings == 0, "a written file reads without warnings (%d)", s_warnings);

    setup();
    s_warnings = 0;
    char text[] = "# comment\r\n"
                  "\n"
                  "[section headers are ignored]\n"
                  "  test.frames=30  \r\n"
                  "test.nothing = 1\n"
                  "test.speed = fast\n"
                  "just some words\n"
                  "OTHER.ENABLED = no";
    CHECK(settings_read_text(text, count_warning) == 2, "two good lines applied");
    CHECK(s_frames == 30 && !s_enabled, "values from a hand-edited file (%d, %d)", s_frames,
          s_enabled);
    CHECK(s_warnings == 3 && s_last_warning_line == 7, "3 warnings, last on line 7 (%d, %d)",
          s_warnings, s_last_warning_line);
    CHECK(s_speed == 1.5f, "a bad value leaves the default (%.2f)", s_speed);
}

static void test_change_hook(void)
{
    setup();
    s_saves = 0;
    settings_set_change_hook(count_save);
    console_run("set test.speed 2");
    console_run("set test.speed nonsense");
    console_run("reset test.speed");
    console_run("reset all");
    console_run("get");
    CHECK(s_saves == 3, "set, reset, and reset all should save (%d saves)", s_saves);
}

static void test_input_limit_and_wrapping(void)
{
    setup();
    /* Longer than the line (an MWScript line can be): it scrolls sideways
     * to keep the cursor in view, up to 255 characters. */
    for (int i = 0; i < 200; i++)
        console_key(i == 0 ? 'a' : 'x');
    CHECK((int)strlen(console_input()) == 200, "input holds a long line (%d)",
          (int)strlen(console_input()));
    int length = 0, cursor = 0;
    const char *shown = console_input_shown(&length, &cursor);
    CHECK(length == CONSOLE_COLUMNS - 3 && cursor == length &&
              shown == console_input() + 200 - length,
          "shown: the end, cursor after it (%d, %d)", length, cursor);
    console_key(CONSOLE_KEY_HOME);
    shown = console_input_shown(&length, &cursor);
    CHECK(shown == console_input() && shown[0] == 'a' && cursor == 0 &&
              length == CONSOLE_COLUMNS - 3,
          "home: the start shown (%d, %d)", length, cursor);
    console_key(CONSOLE_KEY_RIGHT);
    shown = console_input_shown(&length, &cursor);
    CHECK(shown == console_input() && cursor == 1, "a step right doesn't scroll (%d)", cursor);
    console_key(CONSOLE_KEY_END);
    for (int i = 0; i < 100; i++)
        console_key('x');
    CHECK((int)strlen(console_input()) == 255, "input stops at 255 (%d)",
          (int)strlen(console_input()));

    console_run("clear");
    char longtext[CONSOLE_COLUMNS * 2 + 10];
    memset(longtext, 'a', sizeof longtext - 1);
    longtext[sizeof longtext - 1] = '\0';
    console_print(longtext);
    CHECK(console_output_count() == 3, "long text should wrap to 3 lines, got %d",
          console_output_count());
    console_run("clear");
    console_print("word word word word word word word word word word word word word word word "
                  "word word");
    CHECK(console_output_count() == 2, "should wrap to 2 lines, got %d", console_output_count());
    CHECK(console_output_line(0)[strlen(console_output_line(0)) - 1] == 'd',
          "breaks at a space, not mid-word: \"%s\"", console_output_line(0));
    CHECK(strncmp(console_output_line(1), "  word", 6) == 0, "continuation is indented: \"%s\"",
          console_output_line(1));
    console_print("one\ntwo");
    CHECK(strcmp(last_output(), "two") == 0, "newlines split lines: %s", last_output());

    for (int i = 0; i < 500; i++)
        console_printf("line %d", i);
    CHECK(strcmp(last_output(), "line 499") == 0, "newest kept: %s", last_output());
    CHECK(console_output_end() == console_output_count(), "not scrolled");
    console_key(CONSOLE_KEY_PAGE_UP);
    CHECK(console_output_end() < console_output_count(), "page up scrolls back");
    console_key(CONSOLE_KEY_PAGE_DOWN);
    CHECK(console_output_end() == console_output_count(), "page down returns");
}

/* The output kept for scrolling back: by lines, pages, to either end; a
 * scrolled view stays on its lines as more come in (the log goes on
 * printing), and running a command goes back to the newest. */
static void test_scrollback(void)
{
    setup();
    console_set_view_lines(20);
    for (int i = 0; i < 600; i++)
        console_printf("line %d", i);
    CHECK(console_output_count() == 512, "512 lines kept (%d)", console_output_count());
    CHECK(strcmp(console_output_line(0), "line 88") == 0, "the oldest kept: %s",
          console_output_line(0));

    console_key(CONSOLE_KEY_SCROLL_UP);
    console_key(CONSOLE_KEY_SCROLL_UP);
    CHECK(console_output_end() == 510, "two lines back (%d)", console_output_end());
    console_key(CONSOLE_KEY_SCROLL_DOWN);
    CHECK(console_output_end() == 511, "one forward (%d)", console_output_end());
    console_key(CONSOLE_KEY_PAGE_UP);
    CHECK(console_output_end() == 511 - 18, "a page is the view less two (%d)",
          console_output_end());

    const char *shown = console_output_line(console_output_end() - 1);
    char before[32];
    snprintf(before, sizeof before, "%s", shown);
    console_print("more\nlog");
    CHECK(strcmp(console_output_line(console_output_end() - 1), before) == 0,
          "the view stays on \"%s\" (\"%s\")", before,
          console_output_line(console_output_end() - 1));

    console_key(CONSOLE_KEY_SCROLL_TOP);
    CHECK(console_output_end() == 20, "the top: the oldest line at the view's top (%d)",
          console_output_end());
    console_print("while at the top");
    CHECK(console_output_end() == 20, "the top stays the top (%d)", console_output_end());
    console_key(CONSOLE_KEY_PAGE_UP);
    CHECK(console_output_end() == 20, "no further back (%d)", console_output_end());

    console_key(CONSOLE_KEY_SCROLL_BOTTOM);
    CHECK(console_output_end() == console_output_count(), "the bottom");
    console_print("at the bottom");
    CHECK(console_output_end() == console_output_count(), "the bottom follows new lines");

    console_scroll(100);
    type("help");
    console_key(CONSOLE_KEY_ENTER);
    CHECK(console_output_end() == console_output_count(), "a command shows what it prints");
    CHECK(strstr(last_output(), "Ctrl+Home") != NULL, "help ends with the keys: %s", last_output());

    console_set_view_lines(10); /* the on-screen keyboard's */
    console_key(CONSOLE_KEY_PAGE_UP);
    CHECK(console_output_end() == console_output_count() - 8, "its page is 8 (%d of %d)",
          console_output_end(), console_output_count());
    console_set_view_lines(20);

    console_run("clear");
    console_print("one");
    console_key(CONSOLE_KEY_PAGE_UP);
    CHECK(console_output_end() == 1, "fewer lines than the view: nothing to scroll (%d)",
          console_output_end());
}

static char s_args[4][64];
static int s_argc;

static void record_args(int argc, char **argv)
{
    s_argc = argc;
    for (int i = 0; i < argc && i < 4; i++)
        snprintf(s_args[i], sizeof s_args[i], "%s", argv[i]);
}

static void test_quoted_arguments(void)
{
    setup();
    console_add_command("coc", "coc <cell>", record_args);
    console_run("coc \"Seyda Neen, Census and Excise Office\"");
    CHECK(s_argc == 2, "a quoted argument is one word (%d words)", s_argc);
    CHECK(strcmp(s_args[1], "Seyda Neen, Census and Excise Office") == 0, "got \"%s\"", s_args[1]);
    console_run("coc \"Vivec\" next");
    CHECK(s_argc == 3 && strcmp(s_args[1], "Vivec") == 0 && strcmp(s_args[2], "next") == 0,
          "words after a quoted one (%d: %s, %s)", s_argc, s_args[1], s_args[2]);
    console_run("coc \"unterminated quote");
    CHECK(s_argc == 2 && strcmp(s_args[1], "unterminated quote") == 0,
          "an open quote runs to the end: %s", s_args[1]);
}

static void test_choice(void)
{
    static const char *const names[] = { "magic", "fira", "gothic" };
    static const char *const labels[] = { "Magic Cards", "Fira Sans", "Century Gothic" };
    static int font = 1;
    setup();
    CHECK(settings_add_choice("ui.font", &font, names, labels, 3, "the font"), "choice added");
    CHECK(!settings_add_choice("ui.none", &font, names, labels, 0, ""), "no values: refused");
    const Setting *s = settings_find("ui.font");
    CHECK(s->default_value == 1.0f && s->min == 0.0f && s->max == 2.0f, "0 to count - 1");
    CHECK(strcmp(settings_choice_label(s, 2), "Century Gothic") == 0, "label");
    CHECK(settings_choice_label(s, 3) == NULL && settings_choice_label(s, -1) == NULL,
          "out of range: no label");
    CHECK(settings_choice_label(settings_find("test.frames"), 0) == NULL, "not a choice");

    CHECK(settings_parse(s, "GOTHIC") && font == 2, "by name, any case (%d)", font);
    CHECK(settings_parse(s, "Magic Cards") && font == 0, "by label (%d)", font);
    CHECK(settings_parse(s, "1") && font == 1, "by number (%d)", font);
    CHECK(!settings_parse(s, "comic") && font == 1, "unknown name refused (%d)", font);
    CHECK(settings_parse(s, "9") && font == 2, "number clamped (%d)", font);
    CHECK(settings_step(s, 1) == false && font == 2, "stepping stops at the last");
    CHECK(settings_step(s, -1) && font == 1, "steps by one (%d)", font);

    char value[32];
    font = 2;
    settings_format(s, value, sizeof value);
    CHECK(strcmp(value, "gothic") == 0, "formatted as its name (%s)", value);
    char buf[512];
    settings_write_text(buf, sizeof buf);
    CHECK(strstr(buf, "ui.font = gothic\n") != NULL, "written by name:\n%s", buf);
    font = 1;
    CHECK(settings_read_text(buf, NULL) == 1 && font == 2, "read back (%d)", font);
    font = 1;
}

int main(void)
{
    test_quoted_arguments();
    test_choice();
    test_registry();
    test_registry_full();
    test_step();
    test_set_and_get();
    test_fallback();
    test_typing_and_history();
    test_cursor_editing();
    test_changed();
    test_settings_file();
    test_change_hook();
    test_input_limit_and_wrapping();
    test_scrollback();

    if (s_failures) {
        printf("%d check(s) failed\n", s_failures);
        return EXIT_FAILURE;
    }
    printf("all console tests passed\n");
    return EXIT_SUCCESS;
}

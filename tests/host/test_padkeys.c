/*
 * test_padkeys.c - the console's on-screen keyboard's keys (ui/padkeys.c):
 * where they are, and what pressing them types.
 */
#include <stdio.h>
#include <string.h>

#include "core/console.h"
#include "core/settings.h"
#include "ui/padkeys.h"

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

static int find(const char *label)
{
    for (int i = 0; i < padkeys_count(); i++)
        if (strcmp(padkeys_label(i), label) == 0)
            return i;
    printf("  no key \"%s\"\n", label);
    s_failures++;
    return -1;
}

static void press(const char *label)
{
    padkeys_press(find(label));
}

static char s_ran[64];

static void cmd_echo(int argc, char **argv)
{
    snprintf(s_ran, sizeof s_ran, "%s", argc > 1 ? argv[1] : "");
}

static void test_layout(void)
{
    UiRect r[128];
    int n = padkeys_count();
    CHECK(n <= 128, "%d keys", n);
    padkeys_layout(r, 32.0f, 200.0f, 576.0f, 212.0f, 4.0f);
    /* every row fills the width exactly; nothing overlaps; six rows */
    int rows = 0;
    for (int i = 0; i < n; i++) {
        CHECK(r[i].x >= 32.0f - 0.01f && r[i].x + r[i].w <= 608.0f + 0.01f, "key %s at %.1f+%.1f",
              padkeys_label(i), r[i].x, r[i].w);
        CHECK(r[i].y >= 200.0f - 0.01f && r[i].y + r[i].h <= 412.0f + 0.01f, "key %s at y %.1f",
              padkeys_label(i), r[i].y);
        if (i + 1 == n || r[i + 1].y != r[i].y) {
            rows++;
            CHECK(r[i].x + r[i].w > 608.0f - 0.01f, "row %d ends at %.1f", rows, r[i].x + r[i].w);
        }
        for (int j = 0; j < i; j++) {
            bool apart = r[i].x >= r[j].x + r[j].w || r[j].x >= r[i].x + r[i].w ||
                         r[i].y >= r[j].y + r[j].h || r[j].y >= r[i].y + r[i].h;
            CHECK(apart, "%s overlaps %s", padkeys_label(i), padkeys_label(j));
        }
        /* each label fits its key in the console's font (8 pixels a character) */
        CHECK(8.0f * (float)strlen(padkeys_label(i)) <= r[i].w, "%s too long", padkeys_label(i));
    }
    CHECK(rows == PADKEYS_ROWS, "%d rows", rows);
    /* every letter and digit is there */
    for (const char *c = "abcdefghijklmnopqrstuvwxyz0123456789"; *c; c++) {
        char label[2] = { *c, '\0' };
        find(label);
    }
}

static void test_typing(void)
{
    console_reset();
    console_add_command("echo", "echo x", cmd_echo);
    press("e");
    press("c");
    press("h");
    press("o");
    press("Space");
    press("\"");
    press("x");
    press("1");
    CHECK(strcmp(console_input(), "echo \"x1") == 0, "typed: %s", console_input());
    press("Delete");
    press("<-");
    press("<-");
    press("2");
    press("->");
    press("->");
    CHECK(strcmp(console_input(), "echo 2\"x") == 0 && console_cursor() == 8, "edited: %s (%d)",
          console_input(), console_cursor());
    press("Enter");
    CHECK(strcmp(s_ran, "2\"x") == 0, "Enter runs it: %s", s_ran);
    CHECK(console_input()[0] == '\0', "and empties the line: %s", console_input());

    /* words: a leading space only where there isn't one */
    press("set");
    press("x");
    press("to");
    press("1");
    CHECK(strcmp(console_input(), "set x to 1") == 0, "words: %s", console_input());
    press("Enter");
    press("to");
    CHECK(strcmp(console_input(), "to ") == 0, "at the start: %s", console_input());
    press("Enter");
    press("player->");
    press("coc \"");
    CHECK(strcmp(console_input(), "player->coc \"") == 0, "%s", console_input());
}

int main(void)
{
    settings_clear();
    test_layout();
    test_typing();
    if (s_failures) {
        printf("padkeys: %d checks failed\n", s_failures);
        return 1;
    }
    printf("padkeys: all tests passed\n");
    return 0;
}

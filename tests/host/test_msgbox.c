/*
 * test_msgbox.c - a script's MessageBox with buttons (ui/msgbox.c), as
 * OpenMW's InteractiveMessageBox and MessageBoxManager: the controller's
 * focus rules, choosing, and GetButtonPressed giving the button once.
 */
#include <stdio.h>
#include <string.h>

#include "ui/msgbox.h"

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

static void show(int count)
{
    static const char *const labels[] = { "Yes", "No", "Maybe", "Later" };
    msgbox_show("Well?", labels, count);
}

static void test_answer(void)
{
    msgbox_clear();
    CHECK(msgbox_read_pressed() == -1, "nothing pressed before any box");
    show(3);
    CHECK(msgbox_is_open(), "open");
    CHECK(strcmp(msgbox_text(), "Well?") == 0, "its text");
    CHECK(msgbox_button_count() == 3, "three buttons");
    CHECK(strcmp(msgbox_button(2), "Maybe") == 0, "the third is Maybe (%s)", msgbox_button(2));
    CHECK(msgbox_focus() == 0, "the first focused");
    msgbox_move(1);
    msgbox_choose();
    /* chosen: still open, and not pressed, until the manager's next frame */
    CHECK(msgbox_is_open(), "open until the frame");
    CHECK(msgbox_read_pressed() == -1, "not pressed until the frame");
    msgbox_move(1); /* a chosen box doesn't move on */
    msgbox_frame();
    CHECK(!msgbox_is_open(), "closed");
    CHECK(msgbox_read_pressed() == 1, "No pressed");
    CHECK(msgbox_read_pressed() == -1, "then -1: readPressedButton resets");
}

static void test_moves(void)
{
    /* three or more wrap round */
    show(3);
    msgbox_move(-1);
    CHECK(msgbox_focus() == 2, "up from the first goes to the last (%d)", msgbox_focus());
    msgbox_move(1);
    CHECK(msgbox_focus() == 0, "down from the last goes to the first (%d)", msgbox_focus());
    /* two don't */
    show(2);
    msgbox_move(-1);
    CHECK(msgbox_focus() == 0, "two: up from the first stays (%d)", msgbox_focus());
    msgbox_move(1);
    msgbox_move(1);
    CHECK(msgbox_focus() == 1, "two: down from the second stays (%d)", msgbox_focus());
    /* one never moves */
    show(1);
    msgbox_move(1);
    CHECK(msgbox_focus() == 0, "one: stays");
    msgbox_clear();
}

static void test_back(void)
{
    show(2);
    msgbox_back();
    msgbox_frame();
    CHECK(msgbox_is_open(), "B doesn't answer two buttons");
    show(1);
    msgbox_back();
    msgbox_frame();
    CHECK(!msgbox_is_open(), "B answers the only button");
    CHECK(msgbox_read_pressed() == 0, "button 0");
}

static void test_replace(void)
{
    msgbox_clear();
    show(2);
    msgbox_choose();
    show(4); /* replaced before the frame: the new one is open, nothing pressed */
    msgbox_frame();
    CHECK(msgbox_is_open(), "the new box stays open");
    CHECK(msgbox_button_count() == 4, "with its own buttons");
    CHECK(msgbox_read_pressed() == -1, "the old answer is gone");
    msgbox_set_focus(3);
    msgbox_set_focus(9); /* no such button: unchanged */
    CHECK(msgbox_focus() == 3, "the pointer focuses Later (%d)", msgbox_focus());
    msgbox_choose();
    msgbox_frame();
    CHECK(msgbox_read_pressed() == 3, "Later pressed");
    /* answered, then a new box: its pressed button starts at -1 */
    show(2);
    msgbox_choose();
    msgbox_frame();
    show(2);
    CHECK(msgbox_read_pressed() == -1, "a new box forgets the last answer");
    msgbox_clear();
}

static void test_long_labels(void)
{
    static char big[2000];
    memset(big, 'x', sizeof big - 1);
    const char *labels[] = { big, "Short", big };
    msgbox_show("Long", labels, 3);
    CHECK(strlen(msgbox_button(0)) == sizeof big - 1, "the first long label fits");
    CHECK(strcmp(msgbox_button(1), "Short") == 0, "Short fits");
    CHECK(msgbox_button(2)[0] == '\0', "the label past the space is empty");
    CHECK(msgbox_button(3)[0] == '\0', "no fourth button");
    msgbox_clear();
    const char *none[] = { "x" };
    msgbox_show("No buttons", none, 0);
    CHECK(!msgbox_is_open(), "no buttons: no box");
}

int main(void)
{
    test_answer();
    test_moves();
    test_back();
    test_replace();
    test_long_labels();
    if (s_failures) {
        printf("test_msgbox: %d failure(s)\n", s_failures);
        return 1;
    }
    printf("test_msgbox: ok\n");
    return 0;
}

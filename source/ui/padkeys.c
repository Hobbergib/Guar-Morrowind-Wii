#include <stddef.h>

#include "core/console.h"
#include "ui/padkeys.h"

typedef struct PadKey {
    const char *label;
    const char *text; /* typed; NULL: key is a console key */
    int key;          /* CONSOLE_KEY_*, when text is NULL */
    int span;         /* columns */
} PadKey;

#define CH(c)         { c, c, 0, 1 }
#define WORD(l, t, n) { l, t, 0, n }
#define KEY(l, k, n)  { l, NULL, k, n }

/* Row by row, PADKEYS_COLUMNS columns each, a line a row. */
/* clang-format off */
static const PadKey k_keys[] = {
    CH("1"), CH("2"), CH("3"), CH("4"), CH("5"), CH("6"), CH("7"), CH("8"), CH("9"), CH("0"), CH("."), CH("-"),
    CH("q"), CH("w"), CH("e"), CH("r"), CH("t"), CH("y"), CH("u"), CH("i"), CH("o"), CH("p"), CH("\""), CH("'"),
    CH("a"), CH("s"), CH("d"), CH("f"), CH("g"), CH("h"), CH("j"), CH("k"), CH("l"), CH("("), CH(")"), CH("_"),
    CH("z"), CH("x"), CH("c"), CH("v"), CH("b"), CH("n"), CH("m"), CH(","), CH("+"), CH("*"), CH("/"), CH("="),
    CH("<"), CH(">"), CH("!"), CH(":"), WORD("Space", " ", 4), KEY("<-", CONSOLE_KEY_LEFT, 1),
        KEY("->", CONSOLE_KEY_RIGHT, 1), KEY("Delete", CONSOLE_KEY_BACKSPACE, 2),
    WORD("coc \"", "coc \"", 2), WORD("coe", "coe ", 1), WORD("tcl", "tcl", 1), WORD("pick", "pick", 1),
        WORD("player->", "player->", 2), WORD("set", "set ", 1), WORD("to", " to ", 1),
        KEY("Enter", CONSOLE_KEY_ENTER, 3),
};
/* clang-format on */

#define KEY_COUNT ((int)(sizeof k_keys / sizeof k_keys[0]))

int padkeys_count(void)
{
    return KEY_COUNT;
}

void padkeys_layout(UiRect *rects, float x, float y, float w, float h, float gap)
{
    float cw = (w - gap * (PADKEYS_COLUMNS - 1)) / PADKEYS_COLUMNS;
    float rh = (h - gap * (PADKEYS_ROWS - 1)) / PADKEYS_ROWS;
    int column = 0, row = 0;
    for (int i = 0; i < KEY_COUNT; i++) {
        int span = k_keys[i].span;
        rects[i] = (UiRect){ x + (float)column * (cw + gap), y + (float)row * (rh + gap),
                             cw * (float)span + gap * (float)(span - 1), rh };
        column += span;
        if (column >= PADKEYS_COLUMNS) {
            column = 0;
            row++;
        }
    }
}

const char *padkeys_label(int key)
{
    return key >= 0 && key < KEY_COUNT ? k_keys[key].label : "";
}

void padkeys_press(int key)
{
    if (key < 0 || key >= KEY_COUNT)
        return;
    const PadKey *k = &k_keys[key];
    if (!k->text) {
        console_key(k->key);
        return;
    }
    const char *t = k->text;
    int at = console_cursor();
    if (t[0] == ' ' && t[1] && (at == 0 || console_input()[at - 1] == ' '))
        t++; /* a word's leading space, where there's one already */
    for (; *t; t++)
        console_key((unsigned char)*t);
}

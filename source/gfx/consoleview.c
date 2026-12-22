#include <stdio.h>

#include "core/console.h"
#include "gfx/consoleview.h"
#include "gfx/debugtext.h"
#include "gfx/draw2d.h"
#include "ui/consolepad.h"

#define CHAR_WIDTH  8.0f
#define LINE_HEIGHT ((f32)DEBUGTEXT_CONSOLE_LINE)
#define VIEW_LINES  20 /* output lines shown above the prompt */
#define PAD_LINES   10 /* ...with the on-screen keyboard under them (ui/consolepad.h) */
#define PAD         6.0f

static const GXColor k_background = { 0x10, 0x0c, 0x08, 0xf4 };
static const GXColor k_edge = { 0xc8, 0xa8, 0x6a, 0xff };
static const GXColor k_output = { 0xf0, 0xe6, 0xd2, 0xff };
static const GXColor k_prompt = { 0xff, 0xd8, 0x80, 0xff };
static const GXColor k_note_back = { 0x10, 0x0c, 0x08, 0xff }; /* over the line it covers */

void consoleview_draw(void)
{
    if (!console_is_open())
        return;

    /* Full width, from the top of the screen down, so the text stays inside
     * the TV-safe area horizontally. */
    f32 x = UI_SAFE_X;
    f32 top = UI_SAFE_Y;
    int lines = consolepad_is_open() ? PAD_LINES : VIEW_LINES;
    f32 height = PAD * 2.0f + LINE_HEIGHT * (f32)(lines + 1);
    draw2d_rect(draw2d_left(), 0.0f, draw2d_right() - draw2d_left(), top + height, k_background);
    draw2d_rect(draw2d_left(), top + height, draw2d_right() - draw2d_left(), 2.0f, k_edge);

    console_set_view_lines(lines);
    int end = console_output_end();
    int first = end - lines;
    if (first < 0)
        first = 0;
    f32 y = top + PAD + LINE_HEIGHT * (f32)(lines - (end - first));
    for (int i = first; i < end; i++, y += LINE_HEIGHT)
        debugtext_draw_console(x, y, k_output, console_output_line(i));

    /* Scrolled back: how much is newer, on the last line's right. */
    int below = console_output_count() - end;
    if (below > 0) {
        char note[32];
        int len = snprintf(note, sizeof note, " [%d more below]", below);
        f32 note_x = x + CHAR_WIDTH * (f32)(CONSOLE_COLUMNS - len);
        f32 note_y = top + PAD + LINE_HEIGHT * (f32)(lines - 1);
        draw2d_rect(note_x, note_y, CHAR_WIDTH * (f32)len, LINE_HEIGHT, k_note_back);
        debugtext_draw_console(note_x, note_y, k_prompt, note);
    }

    /* The command line, with an underline cursor under the edit position
     * ("] " is two characters). */
    f32 prompt_y = top + PAD + LINE_HEIGHT * (f32)lines;
    int length = 0, cursor = 0;
    const char *input = console_input_shown(&length, &cursor);
    debugtext_printf_console(x, prompt_y, k_prompt, "] %.*s", length, input);
    draw2d_rect(x + CHAR_WIDTH * (f32)(2 + cursor), prompt_y + LINE_HEIGHT - 1.0f, CHAR_WIDTH, 2.0f,
                k_prompt);
}

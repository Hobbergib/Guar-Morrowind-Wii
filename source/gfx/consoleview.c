#include "core/console.h"
#include "core/settings.h"
#include "gfx/consoleview.h"
#include "gfx/debugtext.h"
#include "gfx/draw2d.h"

#define CHAR_WIDTH 8.0f
#define PAD        6.0f

static const GXColor k_background = { 0x10, 0x0c, 0x08, 0xf4 };
static const GXColor k_edge = { 0xc8, 0xa8, 0x6a, 0xff };
static const GXColor k_output = { 0xf0, 0xe6, 0xd2, 0xff };
static const GXColor k_prompt = { 0xff, 0xd8, 0x80, 0xff };

/* Tall text (8 x 16) by default: single-pixel lines blur and flicker when
 * the TV signal is interlaced or goes through an analog-to-HDMI adapter. */
static bool s_tall = true;

void consoleview_init(void)
{
    settings_add_bool("console.tall_text", &s_tall,
                      "the console's text twice as tall (easier to read on a TV)");
}

void consoleview_draw(void)
{
    if (!console_is_open())
        return;

    int char_height = s_tall ? 16 : 8;
    f32 line_height = (f32)char_height + 2.0f;
    int view_lines = s_tall ? 16 : 20; /* output lines shown above the prompt */

    /* Full width, from the top of the screen down, so the text stays inside
     * the TV-safe area horizontally. */
    f32 x = UI_SAFE_X;
    f32 top = UI_SAFE_Y;
    f32 height = PAD * 2.0f + line_height * (f32)(view_lines + 1);
    draw2d_rect(draw2d_left(), 0.0f, draw2d_right() - draw2d_left(), top + height, k_background);
    draw2d_rect(draw2d_left(), top + height, draw2d_right() - draw2d_left(), 2.0f, k_edge);

    int end = console_output_end();
    int first = end - view_lines;
    if (first < 0)
        first = 0;
    f32 y = top + PAD + line_height * (f32)(view_lines - (end - first));
    for (int i = first; i < end; i++, y += line_height)
        debugtext_draw_sized(x, y, (int)CHAR_WIDTH, char_height, k_output, console_output_line(i));

    if (end < console_output_count())
        debugtext_draw_sized(x + CHAR_WIDTH * (CONSOLE_COLUMNS - 12), top + PAD, (int)CHAR_WIDTH,
                             char_height, k_prompt, "(scrolled)");

    /* The command line, with an underline cursor under the edit position
     * ("] " is two characters). */
    f32 prompt_y = top + PAD + line_height * (f32)view_lines;
    debugtext_printf_sized(x, prompt_y, (int)CHAR_WIDTH, char_height, k_prompt, "] %s",
                           console_input());
    draw2d_rect(x + CHAR_WIDTH * (f32)(2 + console_cursor()), prompt_y + (f32)char_height,
                CHAR_WIDTH, 2.0f, k_prompt);
}

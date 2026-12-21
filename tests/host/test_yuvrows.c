/*
 * test_yuvrows.c - screenshot rows: the TV picture's YUV to RGB, rows
 * stretched to 16:9, and the widths a picture is shown at.
 */
#include <stdio.h>
#include <stdlib.h>

#include "core/yuvrows.h"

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

static int near(int a, int b)
{
    return abs(a - b) <= 1;
}

int main(void)
{
    /* Black, white (video range), then pure red's BT.601 values. */
    const uint8_t yuv[12] = { 16, 128, 235, 128, 81, 90, 81, 240, 41, 240, 41, 110 };
    uint8_t rgb[18];
    yuvrows_to_rgb(yuv, rgb, 6);
    CHECK(rgb[0] == 0 && rgb[1] == 0 && rgb[2] == 0, "black: %d %d %d", rgb[0], rgb[1], rgb[2]);
    CHECK(rgb[3] == 255 && rgb[4] == 255 && rgb[5] == 255, "white: %d %d %d", rgb[3], rgb[4],
          rgb[5]);
    CHECK(near(rgb[6], 255) && near(rgb[7], 0) && near(rgb[8], 0), "red: %d %d %d", rgb[6], rgb[7],
          rgb[8]);
    CHECK(near(rgb[12], 0) && near(rgb[13], 0) && near(rgb[14], 255), "blue: %d %d %d", rgb[12],
          rgb[13], rgb[14]);

    /* The same width copies; 2 to 4 blends between them; ends stay put. */
    const uint8_t two[6] = { 0, 100, 200, 200, 100, 0 };
    uint8_t out[3 * 8];
    yuvrows_stretch(two, 2, out, 2);
    CHECK(out[0] == 0 && out[5] == 0 && out[2] == 200, "copy");
    yuvrows_stretch(two, 2, out, 4);
    CHECK(out[0] == 0 && out[3 * 3] == 200, "ends: %d %d", out[0], out[9]);
    CHECK(out[3] == 50 && out[6] == 150, "between: %d %d", out[3], out[6]);
    const uint8_t flat[9] = { 7, 8, 9, 7, 8, 9, 7, 8, 9 };
    yuvrows_stretch(flat, 3, out, 8);
    int same = 1;
    for (int i = 0; i < 24; i++)
        same &= out[i] == flat[i % 3];
    CHECK(same, "a flat row stays flat");

    CHECK(yuvrows_shown_width(480, 0) == 640 && yuvrows_shown_width(480, 1) == 853, "480 lines");
    CHECK(yuvrows_shown_width(576, 0) == 768 && yuvrows_shown_width(576, 1) == 1024, "576 lines");

    if (s_failures)
        printf("test_yuvrows: %d failures\n", s_failures);
    else
        printf("test_yuvrows: ok\n");
    return s_failures != 0;
}

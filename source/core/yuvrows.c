#include <string.h>

#include "core/yuvrows.h"

static uint8_t clamp(int v)
{
    return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
}

void yuvrows_to_rgb(const uint8_t *src, uint8_t *dst, uint32_t width)
{
    for (uint32_t x = 0; x + 1 < width; x += 2, src += 4) {
        int u = src[1] - 128, v = src[3] - 128;
        /* BT.601, video range, in 1/256ths (as tools/converter/shots.py had). */
        int r = 409 * v + 128, g = -100 * u - 208 * v + 128, b = 516 * u + 128;
        for (int k = 0; k < 2; k++) {
            int c = 298 * (src[k * 2] - 16);
            *dst++ = clamp((c + r) >> 8);
            *dst++ = clamp((c + g) >> 8);
            *dst++ = clamp((c + b) >> 8);
        }
    }
}

void yuvrows_stretch(const uint8_t *src, uint32_t width, uint8_t *dst, uint32_t new_width)
{
    if (new_width == width) {
        memcpy(dst, src, width * 3);
        return;
    }
    /* Each new pixel's centre in the old row, in 1/65536ths of a pixel. */
    uint64_t step = ((uint64_t)width << 16) / new_width;
    for (uint32_t x = 0; x < new_width; x++) {
        int64_t at = (int64_t)(x * step + step / 2) - 32768;
        if (at < 0)
            at = 0;
        uint32_t i = (uint32_t)(at >> 16);
        uint32_t f = (uint32_t)(at & 0xFFFF);
        if (i >= width - 1) {
            i = width - 1;
            f = 0;
        }
        const uint8_t *a = src + i * 3;
        const uint8_t *b = f ? a + 3 : a;
        for (int c = 0; c < 3; c++)
            *dst++ = (uint8_t)((a[c] * (65536u - f) + b[c] * f + 32768u) >> 16);
    }
}

uint32_t yuvrows_shown_width(uint32_t height, int widescreen)
{
    return widescreen ? (height * 16 + 4) / 9 : (height * 4 + 1) / 3;
}

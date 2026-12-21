/*
 * test_pngwrite.c - the screenshot PNG encoder: pictures it writes are read
 * back with zlib (chunks, CRCs, the deflate stream, the filters) and must
 * match what went in, pixel for pixel; flat pictures come out small; and a
 * failed write, a too-wide picture or a missing row is reported.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "core/pngwrite.h"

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

typedef struct Sink {
    uint8_t *data;
    uint32_t size, cap;
    int fail_after; /* writes before one fails; -1: never */
} Sink;

static bool sink_out(void *ctx, const uint8_t *data, uint32_t size)
{
    Sink *s = ctx;
    if (s->fail_after == 0)
        return false;
    if (s->fail_after > 0)
        s->fail_after--;
    if (s->size + size > s->cap) {
        s->cap = (s->size + size) * 2;
        s->data = realloc(s->data, s->cap);
    }
    memcpy(s->data + s->size, data, size);
    s->size += size;
    return true;
}

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static int paeth(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

/* Reads a PNG back; the pixels into rgb (width * height * 3), the
 * description into desc. Returns 1 if it's a valid file. */
static int decode(const Sink *s, uint32_t width, uint32_t height, uint8_t *rgb, char *desc)
{
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    if (s->size < 8 || memcmp(s->data, sig, 8) != 0)
        return 0;
    uint8_t *idat = malloc(s->size);
    uint32_t idat_size = 0, at = 8;
    int ended = 0;
    desc[0] = 0;
    while (at + 12 <= s->size) {
        uint32_t len = be32(s->data + at);
        const uint8_t *type = s->data + at + 4, *body = type + 4;
        if (at + 12 + len > s->size)
            break;
        uint32_t crc = (uint32_t)crc32(0, type, 4 + len);
        CHECK(crc == be32(body + len), "chunk %.4s's CRC", (const char *)type);
        CHECK(crc == pngwrite_crc32(0, type, 4 + len), "pngwrite_crc32 differs from zlib's");
        if (!memcmp(type, "IHDR", 4)) {
            CHECK(len == 13 && be32(body) == width && be32(body + 4) == height, "IHDR size");
            CHECK(body[8] == 8 && body[9] == 2 && !body[10] && !body[11] && !body[12], "IHDR");
        } else if (!memcmp(type, "tEXt", 4)) {
            CHECK(!strcmp((const char *)body, "Description"), "tEXt keyword");
            memcpy(desc, body + 12, len - 12);
            desc[len - 12] = 0;
        } else if (!memcmp(type, "IDAT", 4)) {
            CHECK(len <= PNGWRITE_OUT_BYTES, "IDAT of %u bytes", len);
            memcpy(idat + idat_size, body, len);
            idat_size += len;
        } else if (!memcmp(type, "IEND", 4)) {
            ended = 1;
            CHECK(at + 12 == s->size, "bytes after IEND");
        }
        at += 12 + len;
    }
    uint32_t stride = width * 3;
    uLongf raw_size = (uLongf)height * (1 + stride);
    uint8_t *raw = malloc(raw_size + 1);
    uLongf got = raw_size + 1;
    int z = uncompress(raw, &got, idat, idat_size);
    free(idat);
    CHECK(z == Z_OK, "zlib says %d", z);
    CHECK(got == raw_size, "%lu bytes inflated, not %lu", (unsigned long)got,
          (unsigned long)raw_size);
    int valid = ended && z == Z_OK && got == raw_size;
    for (uint32_t y = 0; valid && y < height; y++) {
        const uint8_t *f = raw + y * (1 + stride);
        uint8_t *row = rgb + y * stride;
        const uint8_t *up = y ? row - stride : NULL;
        CHECK(f[0] <= 4 && f[0] != 3, "filter %d", f[0]);
        for (uint32_t x = 0; x < stride; x++) {
            int a = x >= 3 ? row[x - 3] : 0, b = up ? up[x] : 0, c = up && x >= 3 ? up[x - 3] : 0;
            int p = f[0] == 1 ? a : f[0] == 2 ? b : f[0] == 4 ? paeth(a, b, c) : 0;
            row[x] = (uint8_t)(f[1 + x] + p);
        }
    }
    free(raw);
    return valid;
}

static PngWriter s_w;

/* Writes the picture and reads it back; returns the file's size (0: bad). */
static uint32_t round_trip(const char *what, const uint8_t *rgb, uint32_t width, uint32_t height,
                           const char *description)
{
    Sink s = { NULL, 0, 0, -1 };
    bool ok = pngwrite_begin(&s_w, width, height, description, sink_out, &s);
    for (uint32_t y = 0; ok && y < height; y++)
        ok = pngwrite_row(&s_w, rgb + y * width * 3);
    ok = pngwrite_end(&s_w) && ok;
    CHECK(ok, "%s: writing failed", what);
    uint8_t *back = calloc((size_t)width * height * 3, 1);
    char desc[200];
    int valid = decode(&s, width, height, back, desc);
    CHECK(valid, "%s: not a valid PNG", what);
    CHECK(!valid || !memcmp(back, rgb, (size_t)width * height * 3), "%s: pixels differ", what);
    CHECK(!strcmp(desc, description ? description : ""), "%s: description \"%s\"", what, desc);
    uint32_t size = valid ? s.size : 0;
    free(back);
    free(s.data);
    return size;
}

static uint32_t s_seed = 12345;
static uint8_t noise(void)
{
    s_seed = s_seed * 1103515245u + 12345u;
    return (uint8_t)(s_seed >> 16);
}

int main(void)
{
    const uint32_t W = 853, H = 480, raw = W * H * 3;
    uint8_t *rgb = malloc(PNGWRITE_MAX_WIDTH * H * 3);

    /* Something like a game picture: sky, a gradient, flat boxes, some noise, text-like dots. */
    for (uint32_t y = 0; y < H; y++)
        for (uint32_t x = 0; x < W; x++) {
            uint8_t *p = rgb + (y * W + x) * 3;
            if (y < 160) {
                p[0] = (uint8_t)(90 + y / 4), p[1] = (uint8_t)(120 + y / 4), p[2] = 200;
            } else if (x < 300) {
                p[0] = (uint8_t)(x / 3), p[1] = (uint8_t)(y / 2), p[2] = 40;
            } else {
                uint8_t n = noise() & 15;
                p[0] = (uint8_t)(100 + n), p[1] = (uint8_t)(80 + n), p[2] = (uint8_t)(60 + n);
            }
            if (y % 16 < 8 && x % 9 < 5 && y > 400)
                p[0] = p[1] = p[2] = 255;
        }
    uint32_t game = round_trip("game-like", rgb, W, H, "shot");
    printf("  game-like %ux%u: %u bytes, %.0f%% of raw\n", W, H, game, 100.0 * game / raw);
    CHECK(game && game < raw / 2, "a game-like picture should come out under half its size");

    memset(rgb, 0, raw);
    uint32_t black = round_trip("black", rgb, W, H, NULL);
    CHECK(black && black < raw / 50, "a black picture is %u bytes", black);

    for (uint32_t i = 0; i < PNGWRITE_MAX_WIDTH * 64 * 3; i++)
        rgb[i] = noise();
    CHECK(round_trip("noise", rgb, PNGWRITE_MAX_WIDTH, 64, "widest"), "noise");
    CHECK(round_trip("one pixel", rgb, 1, 1, "x"), "one pixel");
    CHECK(round_trip("one column", rgb, 1, 300, NULL), "one column");
    CHECK(round_trip("two pixels", rgb, 2, 2, NULL), "two pixels");

    /* Failures. */
    Sink s = { NULL, 0, 0, 3 };
    bool ok = pngwrite_begin(&s_w, 64, 64, "d", sink_out, &s);
    for (int y = 0; y < 64; y++)
        ok = pngwrite_row(&s_w, rgb) && ok;
    CHECK(!ok && !pngwrite_end(&s_w), "a failed write should fail the picture");
    free(s.data);
    Sink t = { NULL, 0, 0, -1 };
    CHECK(!pngwrite_begin(&s_w, PNGWRITE_MAX_WIDTH + 1, 10, NULL, sink_out, &t), "too wide");
    CHECK(pngwrite_begin(&s_w, 4, 4, NULL, sink_out, &t), "4x4");
    pngwrite_row(&s_w, rgb);
    CHECK(!pngwrite_end(&s_w), "rows missing should fail");
    free(t.data);

    free(rgb);
    if (s_failures)
        printf("test_pngwrite: %d failures\n", s_failures);
    else
        printf("test_pngwrite: ok\n");
    return s_failures != 0;
}

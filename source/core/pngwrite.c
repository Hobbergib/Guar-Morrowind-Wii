#include <stdlib.h>
#include <string.h>

#include "core/pngwrite.h"

#define MIN_MATCH 3u
#define MAX_MATCH 258u
#define MAX_DIST  32768u

/* RFC 1951 3.2.5: each length and distance code's smallest value and
 * extra bits. */
static const uint16_t k_len_base[29] = { 3,  4,  5,  6,   7,   8,   9,   10,  11, 13,
                                         15, 17, 19, 23,  27,  31,  35,  43,  51, 59,
                                         67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const uint8_t k_len_extra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                         2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const uint16_t k_dist_base[30] = { 1,    2,    3,    4,     5,     7,    9,    13,
                                          17,   25,   33,   49,    65,    97,   129,  193,
                                          257,  385,  513,  769,   1025,  1537, 2049, 3073,
                                          4097, 6145, 8193, 12289, 16385, 24577 };
static const uint8_t k_dist_extra[30] = { 0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                          6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

uint32_t pngwrite_crc32(uint32_t crc, const uint8_t *data, uint32_t size)
{
    static uint32_t table[256];
    static bool made;
    if (!made) {
        for (uint32_t n = 0; n < 256; n++) {
            uint32_t c = n;
            for (int k = 0; k < 8; k++)
                c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[n] = c;
        }
        made = true;
    }
    crc = ~crc;
    for (uint32_t i = 0; i < size; i++)
        crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

static void put_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/* A whole chunk: length, type, body, CRC. */
static void write_chunk(PngWriter *w, const char *type, const uint8_t *body, uint32_t size)
{
    uint8_t head[8];
    put_be32(head, size);
    memcpy(head + 4, type, 4);
    uint32_t crc = pngwrite_crc32(pngwrite_crc32(0, head + 4, 4), body, size);
    uint8_t tail[4];
    put_be32(tail, crc);
    if (w->ok)
        w->ok = w->out(w->ctx, head, 8);
    if (w->ok && size)
        w->ok = w->out(w->ctx, body, size);
    if (w->ok)
        w->ok = w->out(w->ctx, tail, 4);
}

/* The IDAT chunk gathered so far, out in one write. */
static void flush_idat(PngWriter *w)
{
    if (!w->chunk_fill)
        return;
    put_be32(w->chunk, w->chunk_fill);
    memcpy(w->chunk + 4, "IDAT", 4);
    put_be32(w->chunk + 8 + w->chunk_fill, pngwrite_crc32(0, w->chunk + 4, 4 + w->chunk_fill));
    if (w->ok)
        w->ok = w->out(w->ctx, w->chunk, 8 + w->chunk_fill + 4);
    w->chunk_fill = 0;
}

static void put_byte(PngWriter *w, uint8_t b)
{
    w->chunk[8 + w->chunk_fill++] = b;
    if (w->chunk_fill == PNGWRITE_OUT_BYTES)
        flush_idat(w);
}

/* n bits of v, lowest first (deflate's order for everything but codes). */
static void put_bits(PngWriter *w, uint32_t v, uint32_t n)
{
    w->bits |= v << w->bit_count;
    w->bit_count += n;
    while (w->bit_count >= 8) {
        put_byte(w, (uint8_t)w->bits);
        w->bits >>= 8;
        w->bit_count -= 8;
    }
}

/* A Huffman code, which goes highest bit first. */
static void put_code(PngWriter *w, uint32_t code, uint32_t n)
{
    uint32_t reversed = 0;
    for (uint32_t i = 0; i < n; i++)
        reversed |= ((code >> i) & 1u) << (n - 1 - i);
    put_bits(w, reversed, n);
}

/* RFC 1951 3.2.6: the fixed literal/length codes. */
static void put_symbol(PngWriter *w, uint32_t s)
{
    if (s < 144)
        put_code(w, 0x30 + s, 8);
    else if (s < 256)
        put_code(w, 0x190 + (s - 144), 9);
    else if (s < 280)
        put_code(w, s - 256, 7);
    else
        put_code(w, 0xC0 + (s - 280), 8);
}

static void put_match(PngWriter *w, uint32_t length, uint32_t dist)
{
    int l = 28;
    while (k_len_base[l] > length)
        l--;
    put_symbol(w, 257 + (uint32_t)l);
    put_bits(w, length - k_len_base[l], k_len_extra[l]);
    int d = 29;
    while (k_dist_base[d] > dist)
        d--;
    put_code(w, (uint32_t)d, 5);
    put_bits(w, dist - k_dist_base[d], k_dist_extra[d]);
}

static uint32_t hash3(const uint8_t *p)
{
    uint32_t v = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16;
    return (v * 2654435761u) >> (32 - PNGWRITE_HASH_BITS);
}

/* How far the bytes at window index i match those dist before them. */
static uint32_t match_length(const PngWriter *w, uint32_t i, uint32_t dist, uint32_t limit)
{
    const uint8_t *a = w->win + i, *b = a - dist;
    uint32_t n = 0;
    while (n < limit && a[n] == b[n])
        n++;
    return n;
}

/* Encodes the window's bytes up to MAX_MATCH from its end, or all of them
 * (last). Tries three earlier places for each: the last one with the same
 * 3 bytes, and 1 and 3 bytes back (runs of a byte, and of a pixel, which
 * filtered rows are full of). */
static void encode(PngWriter *w, bool last)
{
    uint32_t i = w->next - w->base;
    uint32_t stop = last ? w->fill : (w->fill > MAX_MATCH ? w->fill - MAX_MATCH : 0);
    while (i < stop) {
        uint32_t abs = w->base + i;
        uint32_t limit = w->fill - i < MAX_MATCH ? w->fill - i : MAX_MATCH;
        uint32_t best = 0, best_dist = 0;
        if (limit >= MIN_MATCH) {
            uint32_t h = hash3(w->win + i);
            uint32_t seen = w->head[h];
            w->head[h] = abs + 1;
            uint32_t tries[3] = { seen ? abs - (seen - 1) : 0, 1, 3 };
            for (int t = 0; t < 3; t++) {
                uint32_t dist = tries[t];
                if (!dist || dist > MAX_DIST || dist > i)
                    continue;
                uint32_t n = match_length(w, i, dist, limit);
                if (n > best) {
                    best = n;
                    best_dist = dist;
                }
            }
        }
        if (best >= MIN_MATCH) {
            put_match(w, best, best_dist);
            for (uint32_t k = 1; k < best; k++)
                if (w->fill - (i + k) >= MIN_MATCH)
                    w->head[hash3(w->win + i + k)] = abs + k + 1;
            i += best;
        } else {
            put_symbol(w, w->win[i]);
            i++;
        }
    }
    w->next = w->base + i;
}

/* Bytes for the deflate stream (filtered rows). */
static void add_bytes(PngWriter *w, const uint8_t *data, uint32_t size)
{
    uint32_t a = w->adler_a, b = w->adler_b;
    for (uint32_t k = 0; k < size;) {
        /* 5552 bytes at most between the remainders keeps b in 32 bits (zlib's NMAX). */
        uint32_t end = size - k > 5552 ? k + 5552 : size;
        for (; k < end; k++) {
            a += data[k];
            b += a;
        }
        a %= 65521u;
        b %= 65521u;
    }
    w->adler_a = a;
    w->adler_b = b;
    while (size) {
        if (w->fill == PNGWRITE_WINDOW) {
            encode(w, false);
            /* Keep the 32 KB before the next byte to encode; move the rest out. */
            uint32_t at = w->next - w->base;
            uint32_t drop = at > MAX_DIST ? at - MAX_DIST : 0;
            memmove(w->win, w->win + drop, w->fill - drop);
            w->base += drop;
            w->fill -= drop;
        }
        uint32_t room = PNGWRITE_WINDOW - w->fill;
        uint32_t n = size < room ? size : room;
        memcpy(w->win + w->fill, data, n);
        w->fill += n;
        data += n;
        size -= n;
    }
}

bool pngwrite_begin(PngWriter *w, uint32_t width, uint32_t height, const char *description,
                    PngWriteOut out, void *ctx)
{
    w->out = out;
    w->ctx = ctx;
    w->ok = width > 0 && width <= PNGWRITE_MAX_WIDTH && height > 0;
    w->width = width;
    w->height = height;
    w->rows_done = 0;
    w->stride = width * 3;
    memset(w->prev, 0, sizeof w->prev);
    w->base = w->fill = w->next = 0;
    memset(w->head, 0, sizeof w->head);
    w->adler_a = 1;
    w->adler_b = 0;
    w->bits = w->bit_count = 0;
    w->chunk_fill = 0;
    if (!w->ok)
        return false;

    static const uint8_t signature[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    w->ok = out(ctx, signature, sizeof signature);
    uint8_t ihdr[13];
    put_be32(ihdr, width);
    put_be32(ihdr + 4, height);
    ihdr[8] = 8;  /* bits per sample */
    ihdr[9] = 2;  /* RGB */
    ihdr[10] = 0; /* deflate */
    ihdr[11] = 0; /* the five filters */
    ihdr[12] = 0; /* not interlaced */
    write_chunk(w, "IHDR", ihdr, sizeof ihdr);
    if (description && description[0]) {
        uint8_t text[12 + 160];
        uint32_t len = (uint32_t)strlen(description);
        if (len > 160)
            len = 160;
        memcpy(text, "Description", 12); /* the keyword and its 0 */
        memcpy(text + 12, description, len);
        write_chunk(w, "tEXt", text, 12 + len);
    }
    /* The zlib header: deflate, 32 KB window, no dictionary, check bits. */
    put_byte(w, 0x78);
    put_byte(w, 0x01);
    put_bits(w, 0, 1); /* not the last block */
    put_bits(w, 1, 2); /* fixed Huffman codes */
    return w->ok;
}

static uint8_t paeth(int a, int b, int c)
{
    int p = a + b - c;
    int pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    if (pa <= pb && pa <= pc)
        return (uint8_t)a;
    return (uint8_t)(pb <= pc ? b : c);
}

bool pngwrite_row(PngWriter *w, const uint8_t *rgb)
{
    if (!w->ok || w->rows_done >= w->height)
        return w->ok = false;
    static const uint8_t types[4] = { 0, 1, 2, 4 };
    uint32_t best = 0, best_sum = UINT32_MAX;
    for (int t = 0; t < 4; t++) {
        uint8_t *dst = w->tries[t];
        dst[0] = types[t];
        uint32_t sum = 0;
        for (uint32_t x = 0; x < w->stride; x++) {
            int left = x >= 3 ? rgb[x - 3] : 0;
            int up = w->prev[x];
            int corner = x >= 3 ? w->prev[x - 3] : 0;
            int predict = t == 0 ? 0 : t == 1 ? left : t == 2 ? up : paeth(left, up, corner);
            uint8_t v = (uint8_t)(rgb[x] - predict);
            dst[1 + x] = v;
            sum += v < 128 ? v : 256u - v;
        }
        if (sum < best_sum) {
            best_sum = sum;
            best = (uint32_t)t;
        }
    }
    add_bytes(w, w->tries[best], 1 + w->stride);
    memcpy(w->prev, rgb, w->stride);
    w->rows_done++;
    return w->ok;
}

bool pngwrite_end(PngWriter *w)
{
    if (w->ok && w->rows_done == w->height) {
        encode(w, true);
        put_symbol(w, 256); /* the end of this block */
        put_bits(w, 1, 1);  /* an empty last block */
        put_bits(w, 1, 2);
        put_symbol(w, 256);
        if (w->bit_count)
            put_bits(w, 0, 8 - w->bit_count);
        uint32_t adler = w->adler_b << 16 | w->adler_a;
        put_byte(w, (uint8_t)(adler >> 24));
        put_byte(w, (uint8_t)(adler >> 16));
        put_byte(w, (uint8_t)(adler >> 8));
        put_byte(w, (uint8_t)adler);
        flush_idat(w);
        write_chunk(w, "IEND", NULL, 0);
    } else {
        w->ok = false;
    }
    return w->ok;
}

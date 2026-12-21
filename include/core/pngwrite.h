/*
 * pngwrite.h - a PNG encoder for screenshots (gfx/screenshot.c): 8-bit
 * RGB rows in, a PNG file's bytes out, a piece at a time, so a picture
 * never has to be in memory whole. Each row gets the PNG filter that
 * suits it best (none, Sub, Up or Paeth, the usual sum-of-differences
 * guess), and the rows are deflated with LZ77 and the fixed Huffman codes
 * (RFC 1951): no zlib needed on the Wii, and a game picture still comes
 * out a few times smaller than raw. Plain C, no libogc (host-tested
 * against zlib: test_pngwrite.c).
 *
 * Memory: the PngWriter struct only, about 170 KB; the caller gives it
 * (screenshot.c takes it from MEM2 at start-up). Nothing is allocated.
 */
#ifndef GUAR_CORE_PNGWRITE_H
#define GUAR_CORE_PNGWRITE_H

#include <stdbool.h>
#include <stdint.h>

#define PNGWRITE_MAX_WIDTH 1024
#define PNGWRITE_WINDOW    65536u /* bytes kept for matches: twice deflate's 32 KB reach */
#define PNGWRITE_HASH_BITS 14
#define PNGWRITE_OUT_BYTES 16384u /* each IDAT chunk's data, at most */

/* Receives the file's bytes in order; false stops the picture (a write
 * failed). */
typedef bool (*PngWriteOut)(void *ctx, const uint8_t *data, uint32_t size);

typedef struct PngWriter {
    PngWriteOut out;
    void *ctx;
    bool ok;
    uint32_t width, height, rows_done;
    uint32_t stride; /* width * 3 */

    /* Filtering: the row before (unfiltered) and one try per filter. */
    uint8_t prev[PNGWRITE_MAX_WIDTH * 3];
    uint8_t tries[4][1 + PNGWRITE_MAX_WIDTH * 3];

    /* LZ77: win holds the deflate stream's bytes from absolute position
     * base on (fill of them); next is the first not encoded yet. head
     * holds, per hash of 3 bytes, the last position + 1 it was seen at. */
    uint8_t win[PNGWRITE_WINDOW];
    uint32_t base, fill, next;
    uint32_t head[1u << PNGWRITE_HASH_BITS];
    uint32_t adler_a, adler_b;

    /* Bits out, then bytes into an IDAT chunk (8 bytes kept in front for
     * its length and type, 4 after for its CRC). */
    uint32_t bits, bit_count;
    uint8_t chunk[8 + PNGWRITE_OUT_BYTES + 4];
    uint32_t chunk_fill;
} PngWriter;

/* Writes the signature, the header and, if description isn't NULL or
 * empty, a "Description" text chunk with it (Latin-1, as PNG asks). */
bool pngwrite_begin(PngWriter *w, uint32_t width, uint32_t height, const char *description,
                    PngWriteOut out, void *ctx);

/* The next row, top first: width * 3 bytes of R, G, B. */
bool pngwrite_row(PngWriter *w, const uint8_t *rgb);

/* After the last row: the rest of the data and the end chunk. True if
 * every write worked and every row was given. */
bool pngwrite_end(PngWriter *w);

/* The CRC-32 PNG and zip use (exposed for the tests). */
uint32_t pngwrite_crc32(uint32_t crc, const uint8_t *data, uint32_t size);

#endif

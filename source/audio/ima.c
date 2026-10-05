#include "audio/ima.h"

static const int16_t k_steps[89] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,
    25,    28,    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,
    88,    97,    107,   118,   130,   143,   157,   173,   190,   209,   230,   253,   279,
    307,   337,   371,   408,   449,   494,   544,   598,   658,   724,   796,   876,   963,
    1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,  2272,  2499,  2749,  3024,  3327,
    3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,  9493,  10442, 11487,
    12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
};

static const int8_t k_index_change[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };

typedef struct Channel {
    int predictor;
    int index;
} Channel;

static int16_t expand(Channel *c, int nibble)
{
    /* The exact form, as ffmpeg's decoder (which its encoder, that makes
     * the music, aims at); the classic shift-and-add form can differ by 1. */
    int step = k_steps[c->index];
    int diff = ((2 * (nibble & 7) + 1) * step) >> 3;
    c->predictor += (nibble & 8) ? -diff : diff;
    if (c->predictor > 32767)
        c->predictor = 32767;
    if (c->predictor < -32768)
        c->predictor = -32768;
    c->index += k_index_change[nibble];
    if (c->index < 0)
        c->index = 0;
    if (c->index > 88)
        c->index = 88;
    return (int16_t)c->predictor;
}

int ima_block_samples(size_t block_size, int channels)
{
    if (channels < 1 || block_size < (size_t)(4 * channels))
        return 0;
    return 1 + (int)((block_size - 4 * (size_t)channels) * 2 / (size_t)channels);
}

int ima_decode_block(const uint8_t *block, size_t block_size, int channels, int16_t *out)
{
    enum { MAX_CHANNELS = 2 };
    if (channels < 1 || channels > MAX_CHANNELS || block_size < (size_t)(4 * channels) ||
        (block_size - 4 * (size_t)channels) % (4 * (size_t)channels) != 0)
        return 0;
    Channel ch[MAX_CHANNELS];
    for (int c = 0; c < channels; c++) {
        const uint8_t *h = block + 4 * c;
        ch[c].predictor = (int16_t)(h[0] | h[1] << 8);
        ch[c].index = h[2] > 88 ? 88 : h[2];
        out[c] = (int16_t)ch[c].predictor;
    }
    /* Groups of 4 bytes (8 samples) per channel, taking turns. */
    const uint8_t *p = block + 4 * channels;
    const uint8_t *end = block + block_size;
    int frame = 1;
    while (p < end) {
        for (int c = 0; c < channels; c++, p += 4) {
            for (int i = 0; i < 4; i++) {
                out[(frame + 2 * i) * channels + c] = expand(&ch[c], p[i] & 0x0F);
                out[(frame + 2 * i + 1) * channels + c] = expand(&ch[c], p[i] >> 4);
            }
        }
        frame += 8;
    }
    return 1;
}

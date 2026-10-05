/*
 * test_ima.c - IMA ADPCM decoding against ffmpeg's.
 *
 * ima_vectors.h holds two stereo blocks ffmpeg encoded (-c:a adpcm_ima_wav,
 * 32 kHz, 1024-byte blocks) from a synthetic chirp and tone, and the
 * samples ffmpeg decodes from them; ours must match exactly.
 */
#include <stdio.h>
#include <string.h>

#include "audio/ima.h"
#include "ima_vectors.h"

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

int main(void)
{
    CHECK(ima_block_samples(1024, 2) == 1017, "1017 samples a stereo block, got %d",
          ima_block_samples(1024, 2));
    CHECK(ima_block_samples(1024, 1) == 2041, "2041 a mono block, got %d",
          ima_block_samples(1024, 1));

    int16_t out[2 * 1017];
    for (int b = 0; b < 2; b++) {
        CHECK(ima_decode_block(k_ima_blocks + 1024 * b, 1024, 2, out), "block %d decodes", b);
        int mismatches = 0, first = -1;
        for (int i = 0; i < 2 * 1017; i++) {
            if (out[i] != k_ima_expected[b * 2 * 1017 + i]) {
                if (first < 0)
                    first = i;
                mismatches++;
            }
        }
        CHECK(mismatches == 0, "block %d: %d samples differ from ffmpeg, first at %d (%d, not %d)",
              b, mismatches, first, first >= 0 ? out[first] : 0,
              first >= 0 ? k_ima_expected[b * 2 * 1017 + first] : 0);
    }
    CHECK(!ima_decode_block(k_ima_blocks, 1023, 2, out), "a block of the wrong size is refused");
    CHECK(!ima_decode_block(k_ima_blocks, 1024, 3, out), "more than two channels is refused");

    if (s_failures) {
        printf("%d check(s) failed\n", s_failures);
        return 1;
    }
    printf("all ima tests passed\n");
    return 0;
}

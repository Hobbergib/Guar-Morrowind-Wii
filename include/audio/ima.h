/*
 * ima.h - decoding IMA ADPCM, as Microsoft's WAV format stores it.
 *
 * Music is stored this way (guarconv music build, docs/formats.md): 4 bits
 * a sample, about a quarter of 16-bit PCM. The Wii's homebrew sound
 * libraries only play PCM (decoding ADPCM on the DSP needs Nintendo's
 * microcode), so the CPU decodes it: a few operations a sample, under 1% of
 * the CPU for stereo music, where MP3 would take several percent.
 *
 * Plain C with no libogc, so it's tested on a PC (tests/host/test_ima.c).
 */
#ifndef GUAR_AUDIO_IMA_H
#define GUAR_AUDIO_IMA_H

#include <stddef.h>
#include <stdint.h>

/* Samples per channel in a block of block_size bytes. */
int ima_block_samples(size_t block_size, int channels);

/* Decodes one block: per channel a 4-byte header (first sample, little-
 * endian, then the step index), then 4-byte groups of 8 samples (low
 * nibble first), the channels taking turns. Writes ima_block_samples()
 * frames to out, channels interleaved. False if the block is damaged. */
int ima_decode_block(const uint8_t *block, size_t block_size, int channels, int16_t *out);

#endif

#include "core/checksum.h"

#define FNV_PRIME 16777619u

uint32_t checksum_add(uint32_t sum, const void *data, size_t size)
{
    const uint32_t *words = data;
    size_t count = size / 4;
    for (size_t i = 0; i < count; i++)
        sum = (sum ^ words[i]) * FNV_PRIME;
    const unsigned char *tail = (const unsigned char *)(words + count);
    for (size_t i = 0; i < size % 4; i++)
        sum = (sum ^ tail[i]) * FNV_PRIME;
    return sum;
}

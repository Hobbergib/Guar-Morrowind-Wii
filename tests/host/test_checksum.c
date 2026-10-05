/* Host test for core/checksum.c. */
#include <stdio.h>
#include <string.h>

#include "core/checksum.h"

static int failures;

static void expect(int ok, const char *what)
{
    if (!ok) {
        printf("FAIL: %s\n", what);
        failures++;
    }
}

int main(void)
{
    _Alignas(4) unsigned char data[37];
    for (int i = 0; i < 37; i++)
        data[i] = (unsigned char)(i * 7 + 1);
    uint32_t whole = checksum_add(CHECKSUM_START, data, sizeof data);

    expect(checksum_add(CHECKSUM_START, data, 0) == CHECKSUM_START, "empty data changes nothing");
    expect(checksum_add(CHECKSUM_START, data, sizeof data) == whole, "same data, same sum");
    expect(checksum_add(checksum_add(CHECKSUM_START, data, 16), data + 16, 21) == whole,
           "in parts (on a word boundary) equals all at once");

    for (int i = 0; i < 37; i++) {
        data[i] ^= 0x10;
        expect(checksum_add(CHECKSUM_START, data, sizeof data) != whole, "one changed byte shows");
        data[i] ^= 0x10;
    }
    unsigned char swapped[sizeof data];
    _Alignas(4) unsigned char copy[sizeof data];
    memcpy(swapped, data, sizeof data);
    swapped[0] = data[4];
    swapped[4] = data[0];
    memcpy(copy, swapped, sizeof data);
    expect(checksum_add(CHECKSUM_START, copy, sizeof data) != whole, "swapped words show");

    if (failures)
        return 1;
    printf("checksum: all tests passed\n");
    return 0;
}

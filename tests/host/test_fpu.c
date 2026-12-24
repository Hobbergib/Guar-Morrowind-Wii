/* core/fpu.h's square root: the C library's for every float, and for many
 * doubles, whatever the CPU's guess is within the Wii's (2 to the -12.4). */
#include <float.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/fpu.h"

#define WORST 0.0001846 /* frsqrte's largest error, as a part of 1 / root */

static int s_failures;

static void check(double x, double off)
{
    double want = sqrt(x), got = fpu_root_from(x, 1.0 / want * (1.0 + off));
    if (got != want && s_failures++ < 10)
        printf("FAIL: the root of %.17g from a guess %g off: %.17g, not %.17g\n", x, off, got,
               want);
}

static void check_float(float x, double off)
{
    double root = sqrt(x);
    float want = sqrtf(x), got = (float)fpu_root_from(x, 1.0 / root * (1.0 + off));
    if (got != want && s_failures++ < 10)
        printf("FAIL: the root of %.9g from a guess %g off: %.9g, not %.9g\n", x, off, got, want);
}

static uint64_t s_random = 88172645463325252ULL;

static uint64_t next(void) /* xorshift64 */
{
    s_random ^= s_random << 13;
    s_random ^= s_random >> 7;
    s_random ^= s_random << 17;
    return s_random;
}

int main(void)
{
    /* Every digit a float has, for an even and an odd exponent (others only
     * move the answer's), with the guess as far off as it can be. */
    for (uint32_t i = 0; i < 1u << 24; i++) {
        uint32_t bits = (127u << 23) + i;
        float x;
        memcpy(&x, &bits, sizeof x);
        check_float(x, i & 2 ? WORST : -WORST);
    }
    const float edges[] = { FLT_MIN, FLT_MAX, FLT_TRUE_MIN, 1.0f, 4.0f, 0.25f, 2.0f, 3.0f };
    for (size_t i = 0; i < sizeof edges / sizeof edges[0]; i++)
        check_float(edges[i], WORST);

    for (int i = 0; i < 4000000; i++) {
        uint64_t r = next();
        double off = WORST * ((double)(next() >> 11) / (double)(1ULL << 52) - 1.0);
        /* Any double from about 1e-280 to 1e280... */
        uint64_t bits = (r & ((1ULL << 52) - 1)) | ((uint64_t)(93 + (r >> 52) % 1860) << 52);
        double x;
        memcpy(&x, &bits, sizeof x);
        check(x, off);
        /* ...squares, and the next either side of them: the hardest to round. */
        double whole = (double)(r >> 26), square = whole * whole;
        check(square, off);
        check(nextafter(square, 0.0), off);
        check(nextafter(square, INFINITY), off);
    }
    printf(s_failures ? "%d roots wrong\n" : "test_fpu: ok\n", s_failures);
    return s_failures != 0;
}

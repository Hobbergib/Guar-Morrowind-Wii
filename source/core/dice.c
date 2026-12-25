#include "core/dice.h"

#define MODULUS    2147483647u /* minstd_rand's */
#define MULTIPLIER 48271u
#define RANGE      (MODULUS - 2) /* its numbers, less their least: 0 to this */

void dice_seed(Dice *d, uint32_t seed)
{
    d->state = seed % MODULUS;
    if (!d->state)
        d->state = 1;
}

/* The generator's next number, counted from 0. */
static uint32_t next(Dice *d)
{
    /* The remainder by 2^31 - 1, without a 64-bit division. */
    uint64_t product = (uint64_t)d->state * MULTIPLIER;
    uint32_t x = (uint32_t)(product & MODULUS) + (uint32_t)(product >> 31);
    if (x >= MODULUS)
        x -= MODULUS;
    d->state = x;
    return x - 1;
}

/* std::generate_canonical<float>: under 1. */
static float canonical(Dice *d)
{
    float x = (float)next(d) / ((float)RANGE + 1.0f);
    return x < 1.0f ? x : 0.99999994f;
}

float dice_unit(Dice *d)
{
    return canonical(d);
}

uint32_t dice_roll(Dice *d, uint32_t max)
{
    /* std::uniform_int_distribution: numbers past the last whole round of
     * max are drawn again. */
    if (max == 0)
        return 0;
    if (max - 1 >= RANGE)
        return next(d);
    uint32_t scaling = RANGE / max, past = max * scaling, x;
    do
        x = next(d);
    while (x >= past);
    return x / scaling;
}

float dice_deviate(Dice *d, float mean, float deviation)
{
    float a = mean - deviation, b = mean + deviation;
    return canonical(d) * (b - a) + a;
}

/*
 * dice.h - the world's random numbers, as OpenMW rolls them (components/misc/
 * rng.cpp): its generator (std::minstd_rand) and what GNU's C++ library
 * makes of its numbers, so the same seed decides the same things in both
 * (tools/airef compares them roll by roll).
 *
 * Plain C, tested on a PC (tests/host/test_dice.c).
 */
#ifndef GUAR_CORE_DICE_H
#define GUAR_CORE_DICE_H

#include <stdint.h>

typedef struct Dice {
    uint32_t state; /* 1 to 2^31 - 2 */
} Dice;

/* Any seed (0 is taken as 1, as the C++ library does). */
void dice_seed(Dice *dice, uint32_t seed);

/* rollClosedProbability: 0 to 1. */
float dice_unit(Dice *dice);

/* rollDice: 0 to max - 1; 0 if max is 0. */
uint32_t dice_roll(Dice *dice, uint32_t max);

/* deviate: mean, give or take at most deviation. */
float dice_deviate(Dice *dice, float mean, float deviation);

#endif

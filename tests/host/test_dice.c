/* core/dice.c against numbers the C++ library gave for the same seeds
 * (std::minstd_rand, uniform_real_distribution, uniform_int_distribution:
 * what OpenMW's Misc::Rng is made of). 16 million more were compared once
 * by hand; tools/airef compares every one its walks use. */
#include <math.h>
#include <stdio.h>

#include "core/dice.h"

static int s_failures;

#define CHECK(cond)                                                 \
    do {                                                            \
        if (!(cond)) {                                              \
            printf("%s:%d: FAIL: %s\n", __FILE__, __LINE__, #cond); \
            s_failures++;                                           \
        }                                                           \
    } while (0)

int main(void)
{
    Dice d;
    const float units[] = { 0.000157345086f, 0.595227122f, 0.209468231f };
    dice_seed(&d, 7);
    for (int i = 0; i < 3; i++)
        CHECK(fabsf(dice_unit(&d) - units[i]) < 1e-7f);
    const uint32_t rolls[] = { 0, 59, 20, 24, 77, 32, 60, 78 };
    dice_seed(&d, 7);
    for (int i = 0; i < 8; i++)
        CHECK(dice_roll(&d, 100) == rolls[i]);
    const uint32_t states[] = { 337897, 1278240558, 449829614 };
    dice_seed(&d, 7);
    for (int i = 0; i < 3; i++) {
        dice_unit(&d);
        CHECK(d.state == states[i]);
    }

    /* 0 is 1, as a seed; nothing to choose from is 0, and takes no number. */
    Dice zero, one;
    dice_seed(&zero, 0);
    dice_seed(&one, 1);
    CHECK(zero.state == one.state && dice_roll(&zero, 0) == 0 && zero.state == one.state);

    /* Every value comes up, about as often; deviations stay within theirs. */
    int seen[6] = { 0 };
    for (int i = 0; i < 60000; i++) {
        seen[dice_roll(&d, 6)]++;
        float v = dice_deviate(&d, 0.25f, 0.1f);
        if (v < 0.15f - 1e-6f || v > 0.35f + 1e-6f)
            CHECK(!"a deviation within its bounds");
    }
    for (int i = 0; i < 6; i++)
        CHECK(seen[i] > 9500 && seen[i] < 10500);
    printf(s_failures ? "test_dice: %d checks failed\n" : "test_dice: ok\n", s_failures);
    return s_failures != 0;
}

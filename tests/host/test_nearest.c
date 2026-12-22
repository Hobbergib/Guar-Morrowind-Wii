/* The nearest few of many (scene/nearest.c). */
#include <stdio.h>
#include <stdlib.h>

#include "scene/nearest.h"

static int s_failed;
#define CHECK(x)                                                  \
    do {                                                          \
        if (!(x)) {                                               \
            printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); \
            s_failed++;                                           \
        }                                                         \
    } while (0)

static void test_fills_then_replaces(void)
{
    Nearest list[4];
    int n = 0;
    /* Far ones first: the slots before the player's own. */
    for (int i = 0; i < 4; i++)
        n = nearest_offer(list, n, 4, (Nearest){ 0, (uint16_t)i, 1000.0f + (float)i });
    CHECK(n == 4);
    n = nearest_offer(list, n, 4, (Nearest){ 9, 7, 5.0f });
    CHECK(n == 4);
    n = nearest_offer(list, n, 4, (Nearest){ 9, 8, 5000.0f }); /* farther than all: left out */
    CHECK(n == 4);
    nearest_sort(list, n);
    CHECK(list[0].slot == 9 && list[0].index == 7);
    CHECK(list[1].distance2 == 1000.0f && list[3].distance2 == 1002.0f);
    CHECK(nearest_offer(list, 0, 0, (Nearest){ 0, 0, 1.0f }) == 0); /* no room at all */
}

static int by_distance(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return (x > y) - (x < y);
}

/* Any order in: the same nearest as sorting them all. */
static void test_against_sorting(void)
{
    srand(3);
    for (int round = 0; round < 200; round++) {
        enum { ALL = 300, KEPT = 64 };
        static float d[ALL];
        Nearest list[KEPT];
        int n = 0, all = rand() % ALL + 1;
        for (int i = 0; i < all; i++) {
            d[i] = (float)(rand() % 500);
            n = nearest_offer(list, n, KEPT, (Nearest){ 0, (uint16_t)i, d[i] });
        }
        qsort(d, (size_t)all, sizeof d[0], by_distance);
        nearest_sort(list, n);
        CHECK(n == (all < KEPT ? all : KEPT));
        for (int i = 0; i < n; i++)
            CHECK(list[i].distance2 == d[i]);
    }
}

int main(void)
{
    test_fills_then_replaces();
    test_against_sorting();
    if (s_failed)
        return 1;
    printf("nearest: all passed\n");
    return 0;
}

/* Tests for ui/focus.c: moving focus with the D-pad, and pointing. */
#include <assert.h>
#include <stdio.h>

#include "ui/focus.h"

/* A column of four rows, 200 x 30, 10 apart. */
static const UiRect k_column[] = {
    { 100, 100, 200, 30 },
    { 100, 140, 200, 30 },
    { 100, 180, 200, 30 },
    { 100, 220, 200, 30 },
};

/* A 3 x 2 grid of 50 x 50 squares, 10 apart. */
static const UiRect k_grid[] = {
    { 0, 0, 50, 50 },  { 60, 0, 50, 50 },  { 120, 0, 50, 50 },
    { 0, 60, 50, 50 }, { 60, 60, 50, 50 }, { 120, 60, 50, 50 },
};

static void test_column(void)
{
    assert(focus_move(k_column, 4, 0, 0, 1, false) == 1);
    assert(focus_move(k_column, 4, 1, 0, 1, false) == 2);
    assert(focus_move(k_column, 4, 2, 0, -1, false) == 1);
    assert(focus_move(k_column, 4, 3, 0, 1, false) == 3); /* the end, no wrap */
    assert(focus_move(k_column, 4, 3, 0, 1, true) == 0);  /* round to the top */
    assert(focus_move(k_column, 4, 0, 0, -1, true) == 3);
    assert(focus_move(k_column, 4, 1, 1, 0, true) == 1);   /* nothing to the side */
    assert(focus_move(k_column, 4, -1, 0, 1, false) == 0); /* nothing focused yet */
    assert(focus_move(k_column, 0, 0, 0, 1, false) == 0);
}

static void test_grid(void)
{
    assert(focus_move(k_grid, 6, 0, 1, 0, false) == 1);
    assert(focus_move(k_grid, 6, 1, 1, 0, false) == 2);
    assert(focus_move(k_grid, 6, 1, 0, 1, false) == 4); /* straight down, not diagonal */
    assert(focus_move(k_grid, 6, 5, -1, 0, false) == 4);
    assert(focus_move(k_grid, 6, 2, 1, 0, true) == 0); /* wraps along its own row */
    assert(focus_move(k_grid, 6, 5, 1, 0, true) == 3);
    assert(focus_move(k_grid, 6, 4, 0, 1, true) == 1);
}

static void test_pointing(void)
{
    assert(focus_at(k_column, 4, 150, 145) == 1);
    assert(focus_at(k_column, 4, 150, 135) == -1); /* between rows */
    assert(focus_at(k_column, 4, 99, 110) == -1);
    assert(focus_at(k_grid, 6, 125, 65) == 5);
}

int main(void)
{
    test_column();
    test_grid();
    test_pointing();
    printf("focus: all tests passed\n");
    return 0;
}

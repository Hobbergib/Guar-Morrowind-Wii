/* Tests for world/gametime.c: OpenMW's DateTimeManager. */
#include <assert.h>
#include <math.h>
#include <stdio.h>

#include "world/gametime.h"

/* Morrowind.esm's new game: 9 in the morning, 16 Last Seed (7), 3E 427. */
static GameTime start(void)
{
    return (GameTime){ 9.0f, 1, 16, 7, 427, 30.0f };
}

int main(void)
{
    GameTime t = start();
    /* A second at TimeScale 30: 30 game seconds. */
    assert(fabs(gametime_hours(&t, 1.0f) - 30.0 / 3600.0) < 1e-12);
    gametime_advance(&t, 0.5);
    assert(t.hour == 9.5f && t.day == 16 && t.days_passed == 1);

    /* Past midnight: the next day, one more day passed. */
    gametime_advance(&t, 15.0);
    assert(t.hour == 0.5f && t.day == 17 && t.month == 7 && t.days_passed == 2);

    /* Past the end of the month, and of the year. */
    t = (GameTime){ 23.0f, 10, 31, 7, 427, 30.0f };
    gametime_advance(&t, 2.0);
    assert(t.hour == 1.0f && t.day == 1 && t.month == 8 && t.days_passed == 11);
    t = (GameTime){ 23.0f, 10, 31, 11, 427, 30.0f };
    gametime_advance(&t, 1.5);
    assert(t.hour == 0.5f && t.day == 1 && t.month == 0 && t.year == 428);

    /* Several days at once (resting, waiting). */
    t = start();
    gametime_advance(&t, 24.0 * 20 + 1.0);
    assert(t.hour == 10.0f && t.day == 5 && t.month == 8 && t.days_passed == 21);

    /* A script setting the hour past 24 moves the day on, not DaysPassed
     * (OpenMW's setHour); a negative hour is 0. */
    t = start();
    gametime_set_hour(&t, 26.0);
    assert(t.hour == 2.0f && t.day == 17 && t.days_passed == 1);
    gametime_set_hour(&t, -3.0);
    assert(t.hour == 0.0f && t.day == 17);
    /* Just under 24 stays under 24 as a float. */
    gametime_set_hour(&t, 23.9999999);
    assert(t.hour < 24.0f && t.day == 17);

    /* The day past the month's end: the month moves on (28 in Sun's Dawn). */
    t = (GameTime){ 9.0f, 1, 1, 1, 427, 30.0f };
    gametime_set_day(&t, 30);
    assert(t.day == 2 && t.month == 2);
    gametime_set_day(&t, 0);
    assert(t.day == 1 && t.month == 2);

    /* The month past 11: the year moves on; the day fits the month. */
    t = (GameTime){ 9.0f, 1, 31, 0, 427, 30.0f };
    gametime_set_month(&t, 13);
    assert(t.month == 1 && t.year == 428 && t.day == 28);
    gametime_set_month(&t, -5);
    assert(t.month == 0 && t.year == 428);

    printf("gametime: all tests passed\n");
    return 0;
}

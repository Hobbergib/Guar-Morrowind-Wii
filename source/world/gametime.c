#include <math.h>

#include "world/gametime.h"

/* std::nextafter(24.0f, 0.0f): the latest hour a float holds (Duration). */
#define MAX_FLOAT_HOUR 23.999998092651367

int gametime_days_in_month(int month)
{
    static const int k_days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    /* OpenMW throws "month out of range"; nothing sets one, as setMonth
     * keeps it in range, but a game's own Month global could start off. */
    return month >= 0 && month < 12 ? k_days[month] : 31;
}

void gametime_set_day(GameTime *t, int day)
{
    if (day < 1)
        day = 1;
    int month = t->month;
    for (;;) {
        int days = gametime_days_in_month(month);
        if (day <= days)
            break;
        if (month < 11) {
            month++;
        } else {
            month = 0;
            t->year++;
        }
        day -= days;
    }
    t->day = day;
    t->month = month;
}

void gametime_set_hour(GameTime *t, double hour)
{
    if (hour < 0)
        hour = 0;
    /* Duration::fromHours */
    int days = (int)(hour / 24);
    double in_day = fmod(hour, 24);
    t->hour = (float)(in_day < MAX_FLOAT_HOUR ? in_day : MAX_FLOAT_HOUR);
    if (days > 0)
        gametime_set_day(t, days + t->day);
}

void gametime_set_month(GameTime *t, int month)
{
    if (month < 0)
        month = 0;
    int years = month / 12;
    month = month % 12;
    int days = gametime_days_in_month(month);
    if (t->day > days)
        t->day = days;
    t->month = month;
    if (years > 0)
        t->year += years;
}

void gametime_advance(GameTime *t, double hours)
{
    hours += t->hour;
    gametime_set_hour(t, hours);
    int days = (int)(hours / 24);
    if (days > 0)
        t->days_passed += days;
}

double gametime_hours(const GameTime *t, float seconds)
{
    return (seconds * t->scale) / 3600.0;
}

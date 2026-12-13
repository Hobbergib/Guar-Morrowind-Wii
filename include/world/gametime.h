/*
 * gametime.h - the game's calendar, as OpenMW's MWWorld::DateTimeManager:
 * the hour, the day of the month, the month (0-11), the year, the days
 * passed since the game began, and how fast game time runs (TimeScale:
 * game seconds a real second). The globals GameHour, Day, Month, Year,
 * DaysPassed and TimeScale show it (world/globals.c).
 *
 * As OpenMW's: advancing by some hours moves the hour on, and past
 * midnight the day, the month and the year, counting the days passed;
 * setting the hour past 24 moves the day on, setting the day past the
 * month's end moves the month on, setting the month past 11 the year. The
 * months have Morrowind's lengths (28 days in Sun's Dawn, no leap years).
 *
 * Plain C with no libogc dependency, tested on a PC (tests/host/
 * test_gametime.c). Memory: the caller's GameTime.
 */
#ifndef GUAR_WORLD_GAMETIME_H
#define GUAR_WORLD_GAMETIME_H

typedef struct GameTime {
    float hour; /* 0 to just under 24 */
    int days_passed;
    int day;   /* 1 to the month's length */
    int month; /* 0 (Morning Star) to 11 (Evening Star) */
    int year;
    float scale; /* TimeScale */
} GameTime;

/* DateTimeManager::setHour, setDay, setMonth. */
void gametime_set_hour(GameTime *t, double hour);
void gametime_set_day(GameTime *t, int day);
void gametime_set_month(GameTime *t, int month);

/* DateTimeManager::advanceTime: some game hours on. */
void gametime_advance(GameTime *t, double hours);

/* Game hours in so many real seconds (Engine::frame's). */
double gametime_hours(const GameTime *t, float seconds);

int gametime_days_in_month(int month);

#endif

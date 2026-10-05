#include <string.h>

#include "core/framepace.h"

#define SLOT_S (FRAMEPACE_WINDOW_S / FRAMEPACE_SLOTS)

void framepace_init(FramePace *p)
{
    memset(p, 0, sizeof *p);
}

void framepace_counts(const FramePace *p, int *frames, int *missed)
{
    *frames = *missed = 0;
    for (int i = 0; i < FRAMEPACE_SLOTS; i++) {
        *frames += p->frames[i];
        *missed += p->missed[i];
    }
}

/* Starts new slots for the time that passed, forgetting the oldest. */
static void advance(FramePace *p, float dt)
{
    p->slot_age += dt;
    while (p->slot_age >= SLOT_S) {
        p->slot_age -= SLOT_S;
        p->slot = (p->slot + 1) % FRAMEPACE_SLOTS;
        p->frames[p->slot] = p->missed[p->slot] = 0;
    }
}

bool framepace_update(FramePace *p, float busy_ms, float refresh_ms, float dt)
{
    advance(p, dt);
    p->frames[p->slot]++;
    if (busy_ms > refresh_ms)
        p->missed[p->slot]++;

    if (!p->fallen_back) {
        int frames, missed;
        framepace_counts(p, &frames, &missed);
        /* Half a window at least, so a spike right at the start can't. */
        if (frames * 2 * refresh_ms >= FRAMEPACE_WINDOW_S * 1000.0f &&
            (float)missed > FRAMEPACE_MISS_SHARE * (float)frames) {
            p->fallen_back = true;
            p->calm = 0.0f;
            return true;
        }
        return false;
    }
    p->calm = busy_ms < FRAMEPACE_ROOM * refresh_ms ? p->calm + dt : 0.0f;
    if (p->calm >= FRAMEPACE_CALM_S) {
        framepace_init(p); /* a fresh window, so old misses don't drop it again */
        return true;
    }
    return false;
}

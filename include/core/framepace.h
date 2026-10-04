/*
 * framepace.h - the fail-safe for a world that can't hold 60 fps: drops to
 * an even 30 while frames keep missing, and goes back once there's room.
 *
 * At 60 fps (one refresh a frame), a frame whose work takes longer than a
 * refresh is shown a refresh late, and the motion stutters. A spike now and
 * then (loading a heavy cell) is expected; a place that keeps missing is
 * better at a steady 30. So: when more than FRAMEPACE_MISS_SHARE of the
 * frames in the last FRAMEPACE_WINDOW_S seconds missed, show each frame for
 * two refreshes; when every frame for FRAMEPACE_CALM_S seconds has taken
 * under FRAMEPACE_ROOM of a refresh, go back to one.
 *
 * Plain C with no libogc dependency, so it can be unit-tested on a PC
 * (see tests/host/). video.c owns one (video.fallback_30).
 *
 * Memory: the struct (under 200 bytes).
 */
#ifndef GUAR_CORE_FRAMEPACE_H
#define GUAR_CORE_FRAMEPACE_H

#include <stdbool.h>

#define FRAMEPACE_WINDOW_S   2.0f /* how far back misses are counted */
#define FRAMEPACE_MISS_SHARE 0.2f /* missed share of the window that drops to 30 */
#define FRAMEPACE_CALM_S     3.0f /* how long there must be room before going back */
#define FRAMEPACE_ROOM       0.8f /* "room": work under this share of a refresh */
#define FRAMEPACE_SLOTS      32   /* the window in slots of a 16th of a second */

typedef struct FramePace {
    bool fallen_back;            /* showing each frame for an extra refresh */
    float slot_age;              /* seconds into the newest slot */
    int slot;                    /* the newest slot */
    int frames[FRAMEPACE_SLOTS]; /* frames in each slot */
    int missed[FRAMEPACE_SLOTS]; /* ...that took longer than a refresh */
    float calm;                  /* seconds every frame has had room */
} FramePace;

void framepace_init(FramePace *p);

/*
 * Feeds one frame: busy_ms, the CPU and GPU work it took; refresh_ms, one
 * TV refresh; dt, the seconds it was shown for. Returns true when it falls
 * back or goes back (fallen_back says which), for the log.
 */
bool framepace_update(FramePace *p, float busy_ms, float refresh_ms, float dt);

/* Of the last FRAMEPACE_WINDOW_S seconds: frames and missed frames. */
void framepace_counts(const FramePace *p, int *frames, int *missed);

#endif

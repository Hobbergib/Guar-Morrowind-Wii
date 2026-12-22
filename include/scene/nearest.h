/*
 * nearest.h - the nearest few of a frame's candidates: a list that, once
 * full, gives up its farthest for a nearer one (scene/actorsettle.c, which
 * may find more creatures waiting than its list holds).
 *
 * Plain C with no libogc dependency, so it's tested on a PC. Memory: the
 * caller's list.
 */
#ifndef GUAR_SCENE_NEAREST_H
#define GUAR_SCENE_NEAREST_H

#include <stdint.h>

typedef struct Nearest {
    uint16_t slot, index; /* the caller's: which one */
    float distance2;
} Nearest;

/* Puts item in list (count of max taken), in the farthest one's place if
 * it's full and item is nearer. Returns the new count. */
int nearest_offer(Nearest *list, int count, int max, Nearest item);

/* The nearest first; at the same distance, by slot, then index. */
void nearest_sort(Nearest *list, int count);

#endif

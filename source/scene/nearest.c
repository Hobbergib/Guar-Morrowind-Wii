#include <stdlib.h>

#include "scene/nearest.h"

int nearest_offer(Nearest *list, int count, int max, Nearest item)
{
    if (count < max) {
        list[count] = item;
        return count + 1;
    }
    int farthest = -1;
    for (int i = 0; i < count; i++)
        if (farthest < 0 || list[i].distance2 > list[farthest].distance2)
            farthest = i;
    if (farthest >= 0 && item.distance2 < list[farthest].distance2)
        list[farthest] = item;
    return count;
}

static int nearer(const void *a, const void *b)
{
    const Nearest *x = a, *y = b;
    if (x->distance2 != y->distance2)
        return x->distance2 < y->distance2 ? -1 : 1;
    if (x->slot != y->slot)
        return (int)x->slot - (int)y->slot;
    return (int)x->index - (int)y->index;
}

void nearest_sort(Nearest *list, int count)
{
    qsort(list, (size_t)count, sizeof list[0], nearer);
}

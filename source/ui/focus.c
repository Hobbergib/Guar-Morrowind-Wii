#include <math.h>

#include "ui/focus.h"

static float mid_x(const UiRect *r)
{
    return r->x + r->w * 0.5f;
}

static float mid_y(const UiRect *r)
{
    return r->y + r->h * 0.5f;
}

/* The nearest item past 'from' along (dx, dy): ahead > 0 along it. */
static int nearest(const UiRect *items, int count, int current, int dx, int dy, float from_x,
                   float from_y)
{
    int best = -1;
    float best_score = 0.0f;
    for (int i = 0; i < count; i++) {
        if (i == current)
            continue;
        float ox = mid_x(&items[i]) - from_x, oy = mid_y(&items[i]) - from_y;
        float ahead = ox * (float)dx + oy * (float)dy;
        float aside = fabsf(ox * (float)dy) + fabsf(oy * (float)dx);
        if (ahead <= 0.5f)
            continue;
        float score = ahead + 2.0f * aside;
        if (best < 0 || score < best_score) {
            best = i;
            best_score = score;
        }
    }
    return best;
}

int focus_move(const UiRect *items, int count, int current, int dx, int dy, bool wrap)
{
    if (count <= 0)
        return current;
    if (current < 0 || current >= count)
        return 0;
    const UiRect *at = &items[current];
    int next = nearest(items, count, current, dx, dy, mid_x(at), mid_y(at));
    if (next >= 0 || !wrap)
        return next >= 0 ? next : current;
    /* Round to the far side: search the same way from beyond the farthest
     * item the other way, in line with the current one. */
    float far_x = mid_x(at), far_y = mid_y(at);
    for (int i = 0; i < count; i++) {
        if (dx > 0)
            far_x = fminf(far_x, items[i].x);
        if (dx < 0)
            far_x = fmaxf(far_x, items[i].x + items[i].w);
        if (dy > 0)
            far_y = fminf(far_y, items[i].y);
        if (dy < 0)
            far_y = fmaxf(far_y, items[i].y + items[i].h);
    }
    far_x -= (float)dx;
    far_y -= (float)dy;
    next = nearest(items, count, -1, dx, dy, far_x, far_y);
    return next >= 0 ? next : current;
}

bool focus_at_rect(const UiRect *r, float x, float y)
{
    return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h;
}

int focus_at(const UiRect *items, int count, float x, float y)
{
    for (int i = 0; i < count; i++)
        if (focus_at_rect(&items[i], x, y))
            return i;
    return -1;
}

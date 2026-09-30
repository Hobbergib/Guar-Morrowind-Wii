#include <math.h>
#include <string.h>

#include "input/pointer.h"

#define SMOOTHING   0.35f /* 0..1 per frame; higher is snappier but noisier */
#define DEADZONE    1.5f  /* pixels; ignore jitter smaller than this */
#define GRACE       20    /* frames to hold the last position after tracking drops */
#define OVERSHOOT   0.25f /* furthest tracked past an edge, as a fraction of the canvas */

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

void pointer_init(PointerState *p)
{
    memset(p, 0, sizeof(*p));
}

void pointer_update(PointerState *p, bool tracking, float x, float y, float left, float right,
                    float top, float bottom)
{
    if (!tracking) {
        p->lost_frames++;
        if (p->lost_frames > GRACE)
            p->valid = false;
        return;
    }

    /* Aim far off the screen isn't useful and can come from bad readings. */
    float margin_x = (right - left) * OVERSHOOT, margin_y = (bottom - top) * OVERSHOOT;
    x = clampf(x, left - margin_x, right + margin_x);
    y = clampf(y, top - margin_y, bottom + margin_y);

    if (!p->valid) {
        /* Newly found: jump straight there rather than sliding across. */
        p->x = x;
        p->y = y;
    } else {
        float dx = x - p->x, dy = y - p->y;
        if (fabsf(dx) > DEADZONE || fabsf(dy) > DEADZONE) {
            p->x += dx * SMOOTHING;
            p->y += dy * SMOOTHING;
        }
    }

    p->valid = true;
    p->lost_frames = 0;
    p->on_screen = p->x >= left && p->x <= right && p->y >= top && p->y <= bottom;
}

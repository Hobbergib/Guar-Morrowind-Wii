#include <math.h>
#include <string.h>

#include "input/pointer.h"

static PointerTuning s_tuning = {
    .smoothing = 0.35f,
    .deadzone = 1.5f,
    .grace = 340.0f, /* 20 frames at 60 fps, and a little */
    .overshoot = 0.25f,
};

PointerTuning *pointer_tuning(void)
{
    return &s_tuning;
}

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

void pointer_init(PointerState *p)
{
    memset(p, 0, sizeof(*p));
}

void pointer_update(PointerState *p, bool tracking, float x, float y, float left, float right,
                    float top, float bottom, float dt)
{
    if (!tracking) {
        p->lost_ms += dt * 1000.0f;
        if (p->lost_ms > s_tuning.grace)
            p->valid = false;
        return;
    }

    /* Aim far off the screen isn't useful and can come from bad readings. */
    float margin_x = (right - left) * s_tuning.overshoot,
          margin_y = (bottom - top) * s_tuning.overshoot;
    x = clampf(x, left - margin_x, right + margin_x);
    y = clampf(y, top - margin_y, bottom + margin_y);

    if (!p->valid) {
        /* Newly found: jump straight there rather than sliding across. */
        p->x = x;
        p->y = y;
    } else {
        float dx = x - p->x, dy = y - p->y;
        if (fabsf(dx) > s_tuning.deadzone || fabsf(dy) > s_tuning.deadzone) {
            /* The same share per 60th of a second, at any frame rate. */
            float k = s_tuning.smoothing >= 1.0f
                          ? 1.0f
                          : 1.0f - powf(1.0f - s_tuning.smoothing, dt * 60.0f);
            p->x += dx * k;
            p->y += dy * k;
        }
    }

    p->valid = true;
    p->lost_ms = 0.0f;
    p->on_screen = p->x >= left && p->x <= right && p->y >= top && p->y <= bottom;
}

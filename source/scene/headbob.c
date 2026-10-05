#include <math.h>

#include "scene/headbob.h"

void headbob_update(HeadBob *b, float speed, bool on_ground, bool enabled, float dt, float step,
                    float height, float roll_degrees)
{
    /* camera.lua: the speed, limited at very high speeds, smoothed. */
    speed = speed / (1.0f + speed / 500.0f);
    float max_delta = 300.0f * dt;
    b->smoothed_speed += fmaxf(-max_delta, fminf(speed - b->smoothed_speed, max_delta));

    /* head_bobbing.lua */
    b->total_movement += speed * dt;
    b->offset = 0.0f;
    b->roll = 0.0f;
    if (!enabled) {
        b->weight = 0.0f;
        return;
    }
    if (on_ground)
        b->weight = fminf(1.0f, b->weight + dt * 5.0f);
    else
        b->weight = fmaxf(0.0f, b->weight - dt * 5.0f);

    float double_step = step * 2.0f;
    float state = b->total_movement / double_step;
    state -= floorf(state);                               /* 0 to 1 over two steps */
    float step_state = fabsf(state * 4.0f - 2.0f) - 1.0f; /* -1 to 1, then 1 to -1 */
    float effect = (1.0f - cosf(step_state * (float)M_PI / 6.0f)) * 7.5f; /* 0 to 1 */
    float coef = fminf(b->smoothed_speed / 300.0f, 1.0f) * b->weight;
    b->offset = (0.5f - effect) * coef * height; /* -height/2 to height/2 */
    b->roll =
        (step_state > 0.0f ? 1.0f : -1.0f) * effect * coef * roll_degrees * (float)M_PI / 180.0f;
}

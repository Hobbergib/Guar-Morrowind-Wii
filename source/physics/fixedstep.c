#include <math.h>

#include "physics/fixedstep.h"

void fixedstep_init(FixedStep *f)
{
    f->accum = 0.0f;
    f->step_dt = FIXEDSTEP_DT;
    for (int i = 0; i < 4; i++) {
        f->history[i] = FIXEDSTEP_DT;
        f->count[i] = 1;
    }
    f->cursor = 0;
}

/* BudgetMeasurement::get: seconds a step, over the last 4 frames' steps. */
static float budget(const FixedStep *f)
{
    float sum = f->history[0] + f->history[1] + f->history[2] + f->history[3];
    unsigned steps = f->count[0] + f->count[1] + f->count[2] + f->count[3];
    return sum / (float)steps;
}

unsigned fixedstep_begin(FixedStep *f, float frame_seconds, float *step_dt)
{
    f->accum += frame_seconds;
    /* PhysicsTaskScheduler::calculateStepConfig */
    unsigned max_steps = 2;
    unsigned steps = (unsigned)(f->accum / FIXEDSTEP_DT);
    /* time spent per step in terms of the intended physics framerate */
    float measured = fmaxf(0.00001f, budget(f) / FIXEDSTEP_DT);
    if (measured > 0.95f)
        max_steps = 1; /* almost or more than realtime per step */
    if (measured < 0.5f)
        max_steps = (unsigned)ceilf(1.0f / measured); /* fairly cheap */
    if (max_steps > 10)
        max_steps = 10;
    float delta = FIXEDSTEP_DT;
    if (steps > max_steps) {
        /* Fall back to longer steps rather than fall behind, simulating up
         * to exactly now. */
        steps = max_steps;
        delta = fmaxf(f->accum / (float)(steps + 1), FIXEDSTEP_DT);
    }
    f->accum -= (float)steps * delta;
    f->step_dt = delta;
    if (steps)
        f->cursor++;
    *step_dt = delta;
    return steps;
}

void fixedstep_took(FixedStep *f, float seconds, unsigned steps)
{
    f->history[f->cursor % 4] = seconds;
    f->count[f->cursor % 4] = steps;
}

float fixedstep_blend(const FixedStep *f)
{
    float blend = f->accum / f->step_dt;
    return blend < 0.0f ? 0.0f : blend > 1.0f ? 1.0f : blend;
}

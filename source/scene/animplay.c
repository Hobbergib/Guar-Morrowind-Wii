#include <stddef.h>

#include "scene/animplay.h"

static bool loop_due(const AnimPlay *p, const GanGroup *g)
{
    return p->time >= g->loop_stop && p->loops > 0; /* AnimState::shouldLoop */
}

bool animplay_start(AnimPlay *p, const AnimSet *set, AnimGroupId group, float completion,
                    uint32_t loops)
{
    const GanGroup *g = animset_group(set, group);
    p->group = ANIM_GROUPS;
    p->playing = false;
    p->time = 0.0f;
    p->speed = 1.0f;
    p->loops = 0;
    if (!g)
        return false;
    p->group = (uint8_t)group;
    p->time = g->length * completion;
    p->loops = loops;
    p->playing = p->time < g->length;
    if (loop_due(p, g)) {
        p->loops--;
        p->time = g->loop_start;
        p->playing = true;
    }
    return true;
}

float animplay_completion(const AnimPlay *p, const AnimSet *set)
{
    const GanGroup *g = animset_group(set, (AnimGroupId)p->group);
    return g && g->length > 0.0f ? p->time / g->length : 0.0f;
}

/* Animation::updatePosition: how far the movement root goes between two
 * times. */
static void move_on(const AnimSet *set, AnimGroupId group, float from, float to, float moved[2])
{
    float a[2], b[2];
    animset_root(set, group, from, a);
    animset_root(set, group, to, b);
    moved[0] += b[0] - a[0];
    moved[1] += b[1] - a[1];
}

void animplay_run(AnimPlay *p, const AnimSet *set, float dt, float moved[2])
{
    const AnimGroupId group = (AnimGroupId)p->group;
    const GanGroup *g = animset_group(set, group);
    if (!g)
        return;
    float left = dt * p->speed;
    while (p->playing) {
        if (!loop_due(p, g)) {
            /* On to where it's due next: the loop's end, or the group's. */
            float next = p->loops > 0 && p->time < g->loop_stop ? g->loop_stop : g->length;
            float target = p->time + left;
            float to = target < next ? target : next;
            move_on(set, group, p->time, to, moved);
            left = target - to;
            p->time = to;
            p->playing = p->time < g->length;
        }
        if (loop_due(p, g)) {
            p->loops--;
            p->time = g->loop_start;
            p->playing = true;
            if (p->time >= g->loop_stop)
                break;
        }
        if (left <= 0.0f)
            break;
    }
}

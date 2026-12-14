#include <math.h>
#include <stddef.h>
#include <string.h>

#include "scene/animkeys.h"

_Static_assert(sizeof(AnimHeader) == 16, "an animation section's header is 16 bytes");
_Static_assert(sizeof(AnimGroup) == 20, "an animation group is 20 bytes");
_Static_assert(sizeof(AnimChannel) == 8, "an animation channel is 8 bytes");
_Static_assert(sizeof(AnimTrack) == 96, "an animation track is 96 bytes");

static const int s_width[ANIMKEYS_CHANNELS] = { 4, 3, 1 };

/* Floats a key takes: its time, its value, and a Hermite key's tangents. */
static uint32_t stride(int width, uint8_t kind)
{
    return 1u + (uint32_t)width * (kind == ANIMKEYS_HERMITE ? 3u : 1u);
}

bool animkeys_view(const uint8_t *section, uint32_t size, uint16_t bone_count, AnimView *view)
{
    memset(view, 0, sizeof *view);
    if (!section || size < sizeof(AnimHeader) || ((uintptr_t)section & 3))
        return false;
    const AnimHeader *h = (const AnimHeader *)section;
    if (h->track_count > ANIMKEYS_MAX_TRACKS)
        return false;
    if (h->flags & ANIMKEYS_HAS_GROUP) {
        if (h->tracks_offset < sizeof(AnimHeader) + sizeof(AnimGroup) || size < h->tracks_offset)
            return false;
        const AnimGroup *g = (const AnimGroup *)(section + sizeof(AnimHeader));
        if (g->accum != ANIMKEYS_NO_BONE && g->accum >= bone_count)
            return false;
        if (!(g->start <= g->loop_stop) || !(g->loop_start <= g->loop_stop))
            return false; /* also NaN */
    } else if (h->tracks_offset < sizeof(AnimHeader)) {
        return false;
    }
    if (h->tracks_offset % 4 || h->tracks_offset > size ||
        h->track_count > (size - h->tracks_offset) / sizeof(AnimTrack))
        return false;
    if (h->keys_offset % 4 || h->keys_offset > size ||
        h->float_count > (size - h->keys_offset) / sizeof(float))
        return false;
    const AnimTrack *tracks = (const AnimTrack *)(section + h->tracks_offset);
    for (int i = 0; i < h->track_count; i++) {
        const AnimTrack *t = &tracks[i];
        if (t->bone >= bone_count)
            return false;
        if (t->mode != ANIMKEYS_CYCLE && t->mode != ANIMKEYS_REVERSE &&
            t->mode != ANIMKEYS_CONSTANT)
            return false;
        for (int c = 0; c < ANIMKEYS_CHANNELS; c++) {
            const AnimChannel *ch = &t->channels[c];
            if (ch->count == 0)
                continue;
            bool known = ch->kind == ANIMKEYS_LINEAR || ch->kind == ANIMKEYS_STEP ||
                         (ch->kind == ANIMKEYS_HERMITE && c != ANIMKEYS_ROTATION);
            if (!known)
                return false;
            uint64_t end = (uint64_t)ch->first + (uint64_t)ch->count * stride(s_width[c], ch->kind);
            if (end > h->float_count)
                return false;
        }
    }
    animkeys_point(section, view);
    return true;
}

void animkeys_point(const uint8_t *section, AnimView *view)
{
    const AnimHeader *h = (const AnimHeader *)section;
    view->header = h;
    view->group =
        (h->flags & ANIMKEYS_HAS_GROUP) ? (const AnimGroup *)(section + sizeof(AnimHeader)) : NULL;
    view->tracks = (const AnimTrack *)(section + h->tracks_offset);
    view->keys = (const float *)(section + h->keys_offset);
}

float animkeys_time(const AnimTrack *t, double clock)
{
    float time = (float)(t->frequency * clock) + t->phase;
    if (time >= t->start && time <= t->stop)
        return time;
    float delta = t->stop - t->start;
    if (t->mode == ANIMKEYS_CYCLE || t->mode == ANIMKEYS_REVERSE) {
        if (delta <= 0.0f)
            return t->start;
        float cycles = (time - t->start) / delta;
        float remainder = (cycles - floorf(cycles)) * delta;
        if (t->mode == ANIMKEYS_REVERSE && ((int)fabsf(floorf(cycles))) % 2 == 1)
            return t->stop - remainder; /* odd cycles go back */
        return t->start + remainder;
    }
    if (time < t->start)
        return t->start;
    if (time > t->stop)
        return t->stop;
    return time;
}

double animkeys_group_time(const AnimGroup *g, double clock)
{
    double time = (double)g->start + clock;
    if (time < g->loop_stop)
        return time;
    double span = (double)g->loop_stop - (double)g->loop_start;
    if (span <= 0.0)
        return g->loop_start;
    return (double)g->loop_start + fmod(time - (double)g->loop_stop, span);
}

/* osg::Quat::slerp: the short way round, straight when nearly equal. */
static void slerp(float f, const float *a, const float *b, float *out)
{
    float cos_omega = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    float sign = 1.0f;
    if (cos_omega < 0.0f) {
        cos_omega = -cos_omega;
        sign = -1.0f;
    }
    float scale_a, scale_b;
    if (1.0f - cos_omega > 0.00001f) {
        float omega = acosf(cos_omega > 1.0f ? 1.0f : cos_omega);
        float sin_omega = sinf(omega);
        scale_a = sinf((1.0f - f) * omega) / sin_omega;
        scale_b = sinf(f * omega) / sin_omega;
    } else {
        scale_a = 1.0f - f;
        scale_b = f;
    }
    for (int k = 0; k < 4; k++)
        out[k] = a[k] * scale_a + sign * b[k] * scale_b;
}

void animkeys_value(const AnimView *view, const AnimChannel *ch, int width, float time, float *out)
{
    uint32_t step = stride(width, ch->kind);
    const float *keys = view->keys + ch->first;
    const float *first = keys, *last = keys + (ch->count - 1) * step;
    if (time <= first[0]) {
        memcpy(out, first + 1, (size_t)width * sizeof(float));
        return;
    }
    /* ValueInterpolator::interpKey: the first key at or after time */
    uint32_t lo = 0, hi = ch->count;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (keys[mid * step] < time)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo == ch->count) {
        memcpy(out, last + 1, (size_t)width * sizeof(float));
        return;
    }
    const float *a = keys + (lo - 1) * step, *b = keys + lo * step;
    if (b[0] == a[0]) {
        memcpy(out, a + 1, (size_t)width * sizeof(float));
        return;
    }
    float f = (time - a[0]) / (b[0] - a[0]);
    const float *va = a + 1, *vb = b + 1;
    if (ch->kind == ANIMKEYS_STEP) {
        memcpy(out, f > 0.5f ? vb : va, (size_t)width * sizeof(float));
    } else if (width == 4) {
        slerp(f, va, vb, out);
    } else if (ch->kind == ANIMKEYS_HERMITE) {
        const float *out_a = a + 1 + 2 * width, *in_b = b + 1 + width;
        float f2 = f * f, f3 = f2 * f;
        float b1 = 2.0f * f3 - 3.0f * f2 + 1.0f, b2 = -2.0f * f3 + 3.0f * f2;
        float b3 = f3 - 2.0f * f2 + f, b4 = f3 - f2;
        for (int k = 0; k < width; k++)
            out[k] = va[k] * b1 + vb[k] * b2 + out_a[k] * b3 + in_b[k] * b4;
    } else {
        for (int k = 0; k < width; k++)
            out[k] = va[k] + (vb[k] - va[k]) * f;
    }
}

/* osg::Matrix::setRotate: the rotation of q, of any length (none: zero). */
static void quat_matrix(const float *q, float r[9])
{
    float w = q[0], x = q[1], y = q[2], z = q[3];
    float length2 = w * w + x * x + y * y + z * z;
    if (length2 <= 1e-30f) {
        memset(r, 0, 9 * sizeof(float));
        return;
    }
    float s = 2.0f / length2;
    r[0] = 1.0f - s * (y * y + z * z);
    r[1] = s * (x * y - w * z);
    r[2] = s * (x * z + w * y);
    r[3] = s * (x * y + w * z);
    r[4] = 1.0f - s * (x * x + z * z);
    r[5] = s * (y * z - w * x);
    r[6] = s * (x * z - w * y);
    r[7] = s * (y * z + w * x);
    r[8] = 1.0f - s * (x * x + y * y);
}

void animkeys_local(const AnimView *view, const AnimTrack *t, double clock, SkinMtx out)
{
    if ((t->flags & ANIMKEYS_GROUP_TIMED) && view->group)
        clock = animkeys_group_time(view->group, clock);
    float time = animkeys_time(t, clock);
    float rotation[9], translation[3], scale;
    const AnimChannel *ch = t->channels;
    if (ch[ANIMKEYS_ROTATION].count) {
        float q[4];
        animkeys_value(view, &ch[ANIMKEYS_ROTATION], 4, time, q);
        quat_matrix(q, rotation);
    } else {
        memcpy(rotation, t->rest_rotation, sizeof rotation);
    }
    if (ch[ANIMKEYS_TRANSLATION].count)
        animkeys_value(view, &ch[ANIMKEYS_TRANSLATION], 3, time, translation);
    else
        memcpy(translation, t->rest_translation, sizeof translation);
    if (ch[ANIMKEYS_SCALE].count)
        animkeys_value(view, &ch[ANIMKEYS_SCALE], 1, time, &scale);
    else
        scale = t->rest_scale;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++)
            out[i][j] = rotation[3 * i + j] * scale;
        out[i][3] = translation[i];
    }
}

void animkeys_pose(const AnimView *view, double clock, SkinMtx *locals)
{
    for (int i = 0; i < view->header->track_count; i++) {
        const AnimTrack *t = &view->tracks[i];
        animkeys_local(view, t, clock, locals[t->bone]);
    }
    const AnimGroup *g = view->group;
    if (g && g->accum != ANIMKEYS_NO_BONE) {
        locals[g->accum][0][3] = 0.0f; /* ResetAccumRootCallback: X and Y accumulate */
        locals[g->accum][1][3] = 0.0f;
    }
}

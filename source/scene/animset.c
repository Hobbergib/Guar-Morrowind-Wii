#include <math.h>
#include <stddef.h>
#include <string.h>

#include "scene/animset.h"

_Static_assert(sizeof(GanHeader) == 48, "a .gan header is 48 bytes");
_Static_assert(sizeof(GanBone) == 56, "a .gan bone is 56 bytes");
_Static_assert(sizeof(GanGroup) == 32, "a .gan group is 32 bytes");
_Static_assert(sizeof(GanTrack) == 16, "a .gan track is 16 bytes");
_Static_assert(sizeof(GanTurn) == 10, "a .gan rotation key is 10 bytes");
_Static_assert(sizeof(GanVector) == 16, "a .gan vector key is 16 bytes");

static const char *const k_names[ANIM_GROUPS] = {
    "idle",          "idle2",          "idle3",           "idle4",         "idle5",
    "idle6",         "idle7",          "idle8",           "idle9",         "walkforward",
    "walkback",      "walkleft",       "walkright",       "turnleft",      "turnright",
    "runforward",    "idleswim",       "swimwalkforward", "swimwalkback",  "swimwalkleft",
    "swimwalkright", "swimrunforward", "swimturnleft",    "swimturnright", "death1",
    "swimdeath",
};

static bool inside(uint32_t size, uint32_t offset, uint64_t count, uint32_t item)
{
    return offset % 4 == 0 && offset <= size && count <= (size - offset) / item;
}

/* count keys from first are in a pool of total, their ticks rising. */
static bool turns_valid(const AnimSet *s, uint32_t first, uint32_t count)
{
    if (first > s->header->turn_count || count > s->header->turn_count - first)
        return false;
    for (uint32_t i = 1; i < count; i++)
        if (s->turns[first + i].tick <= s->turns[first + i - 1].tick)
            return false;
    return true;
}

static bool vectors_valid(const AnimSet *s, uint32_t first, uint32_t count)
{
    if (first > s->header->vector_count || count > s->header->vector_count - first)
        return false;
    for (uint32_t i = 1; i < count; i++)
        if (s->vectors[first + i].tick <= s->vectors[first + i - 1].tick)
            return false;
    return true;
}

bool animset_parse(AnimSet *set, const uint8_t *file, uint32_t size)
{
    memset(set, 0, sizeof *set);
    const GanHeader *h = (const GanHeader *)file;
    if (!file || size < sizeof *h || ((uintptr_t)file & 3) || memcmp(h->magic, "GANS", 4) != 0 ||
        h->version != 1 || h->bone_count > ANIMSET_MAX_BONES ||
        (h->root != ANIMSET_NO_BONE && h->root >= h->bone_count))
        return false;
    if (!inside(size, h->bones_offset, h->bone_count, sizeof(GanBone)) ||
        !inside(size, h->groups_offset, h->group_count, sizeof(GanGroup)) ||
        !inside(size, h->tracks_offset, (uint64_t)h->group_count * h->bone_count,
                sizeof(GanTrack)) ||
        !inside(size, h->vectors_offset, h->vector_count, sizeof(GanVector)) ||
        !inside(size, h->turns_offset, h->turn_count, sizeof(GanTurn)) ||
        !inside(size, h->names_offset, h->names_size, 1) || !h->names_size ||
        file[h->names_offset + h->names_size - 1] != '\0')
        return false;
    animset_rebase(set, file);
    memset(set->group, -1, sizeof set->group);
    const char *names = (const char *)file + h->names_offset;
    bool good = true;
    for (int i = 0; i < h->bone_count && good; i++)
        good = set->bones[i].name < h->names_size;
    for (int i = 0; i < h->group_count && good; i++) {
        const GanGroup *g = &set->groups[i];
        /* Written so that a NaN fails too. */
        good = g->name < h->names_size && g->first_track == (uint32_t)i * h->bone_count &&
               0.0f <= g->loop_start && g->loop_start <= g->loop_stop &&
               g->loop_stop <= g->length && g->length < 3600.0f && isfinite(g->velocity);
        for (int b = 0; b < h->bone_count && good; b++) {
            const GanTrack *t = &set->tracks[g->first_track + (uint32_t)b];
            good = turns_valid(set, t->turns, t->turn_count) &&
                   vectors_valid(set, t->vectors, t->move_count) &&
                   vectors_valid(set, t->vectors + t->move_count, t->scale_count);
        }
        for (int id = 0; id < ANIM_GROUPS && good; id++)
            if (strcmp(names + g->name, k_names[id]) == 0)
                set->group[id] = (int8_t)i;
    }
    if (!good)
        memset(set, 0, sizeof *set);
    return good;
}

void animset_rebase(AnimSet *set, const uint8_t *file)
{
    const GanHeader *h = (const GanHeader *)file;
    set->header = h;
    set->bones = (const GanBone *)(file + h->bones_offset);
    set->groups = (const GanGroup *)(file + h->groups_offset);
    set->tracks = (const GanTrack *)(file + h->tracks_offset);
    set->vectors = (const GanVector *)(file + h->vectors_offset);
    set->turns = (const GanTurn *)(file + h->turns_offset);
}

const char *animset_name(AnimGroupId id)
{
    return id < ANIM_GROUPS ? k_names[id] : "";
}

const GanGroup *animset_group(const AnimSet *set, AnimGroupId id)
{
    if (!set || !set->header || id >= ANIM_GROUPS || set->group[id] < 0)
        return NULL;
    return &set->groups[set->group[id]];
}

/* Two keys around a tick and how far between them it is: *a and *b the
 * same at either end. Ticks rise, so halving finds the first key past it. */
#define FIND_KEYS(keys, count, tick, a, b, f)              \
    do {                                                   \
        uint32_t lo = 0, hi = (count);                     \
        while (lo < hi) {                                  \
            uint32_t mid = (lo + hi) / 2;                  \
            if ((float)(keys)[mid].tick <= (tick))         \
                lo = mid + 1;                              \
            else                                           \
                hi = mid;                                  \
        }                                                  \
        (a) = &(keys)[lo ? lo - 1 : 0];                    \
        (b) = &(keys)[lo < (count) ? lo : (count) - 1];    \
        float from = (float)(a)->tick;                     \
        float span = (float)(b)->tick - from;              \
        (f) = span > 0.0f ? ((tick) - from) / span : 0.0f; \
    } while (0)

static void vector_at(const GanVector *keys, uint32_t count, float tick, float out[3])
{
    const GanVector *a, *b;
    float f;
    FIND_KEYS(keys, count, tick, a, b, f);
    for (int k = 0; k < 3; k++)
        out[k] = a->v[k] + (b->v[k] - a->v[k]) * f;
}

/* The rotation at a tick, times scale, as a matrix's first three columns:
 * the keys' quaternions interpolated straight, whatever length that leaves
 * divided out. */
static void turn_at(const GanTurn *keys, uint32_t count, float tick, float scale, SkinMtx out)
{
    const GanTurn *a, *b;
    float f;
    FIND_KEYS(keys, count, tick, a, b, f);
    float w = (float)a->w + (float)(b->w - a->w) * f;
    float x = (float)a->x + (float)(b->x - a->x) * f;
    float y = (float)a->y + (float)(b->y - a->y) * f;
    float z = (float)a->z + (float)(b->z - a->z) * f;
    float length2 = w * w + x * x + y * y + z * z;
    float s = length2 > 0.0f ? 2.0f * scale / length2 : 0.0f;
    float xs = x * s, ys = y * s, zs = z * s;
    float wx = w * xs, wy = w * ys, wz = w * zs;
    float xx = x * xs, xy = x * ys, xz = x * zs;
    float yy = y * ys, yz = y * zs, zz = z * zs;
    out[0][0] = scale - (yy + zz);
    out[0][1] = xy - wz;
    out[0][2] = xz + wy;
    out[1][0] = xy + wz;
    out[1][1] = scale - (xx + zz);
    out[1][2] = yz - wx;
    out[2][0] = xz - wy;
    out[2][1] = yz + wx;
    out[2][2] = scale - (xx + yy);
}

void animset_pose(const AnimSet *set, AnimGroupId id, float time, const uint16_t *map,
                  int bone_count, SkinMtx *locals)
{
    const GanGroup *g = animset_group(set, id);
    if (!g)
        return;
    float tick = time * ANIMSET_TICKS;
    for (int i = 0; i < bone_count; i++) {
        uint32_t at = map[i];
        if (at >= set->header->bone_count)
            continue;
        const GanBone *bone = &set->bones[at];
        const GanTrack *t = &set->tracks[g->first_track + at];
        const GanVector *vectors = &set->vectors[t->vectors];
        float moved[3] = { bone->translation[0], bone->translation[1], bone->translation[2] };
        float scale = bone->scale;
        if (t->scale_count) {
            float v[3];
            vector_at(vectors + t->move_count, t->scale_count, tick, v);
            scale = v[0];
        }
        if (t->move_count)
            vector_at(vectors, t->move_count, tick, moved);
        if (t->turn_count) {
            turn_at(&set->turns[t->turns], t->turn_count, tick, scale, locals[i]);
        } else {
            for (int r = 0; r < 3; r++)
                for (int c = 0; c < 3; c++)
                    locals[i][r][c] = bone->rotation[3 * r + c] * scale;
        }
        bool root = at == set->header->root; /* ResetAccumRootCallback: x and y accumulate */
        locals[i][0][3] = root ? 0.0f : moved[0];
        locals[i][1][3] = root ? 0.0f : moved[1];
        locals[i][2][3] = moved[2];
    }
}

void animset_root(const AnimSet *set, AnimGroupId id, float time, float out[2])
{
    out[0] = out[1] = 0.0f;
    const GanGroup *g = animset_group(set, id);
    if (!g || set->header->root == ANIMSET_NO_BONE)
        return;
    const GanTrack *t = &set->tracks[g->first_track + set->header->root];
    if (!t->move_count)
        return;
    float at[3];
    vector_at(&set->vectors[t->vectors], t->move_count, time * ANIMSET_TICKS, at);
    out[0] = at[0];
    out[1] = at[1];
}

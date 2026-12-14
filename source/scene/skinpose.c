#include <stddef.h>
#include <string.h>

#include "scene/skinpose.h"

_Static_assert(sizeof(SkinHeader) == 32, "a skin section's header is 32 bytes");
_Static_assert(sizeof(SkinBone) == 52, "a skin bone is 52 bytes");
_Static_assert(sizeof(SkinBinding) == 100, "a skin binding is 100 bytes");
_Static_assert(sizeof(SkinEnvelope) == 20, "a skin envelope is 20 bytes");
_Static_assert(sizeof(SkinPalette) == 24, "a skin palette is 24 bytes");

static bool inside(uint32_t size, uint32_t offset, uint32_t count, uint32_t item)
{
    return offset % 4 == 0 && offset <= size && count <= (size - offset) / item;
}

bool skinpose_view(const uint8_t *section, uint32_t size, uint16_t batch_count, SkinView *view)
{
    memset(view, 0, sizeof *view);
    if (!section || size < sizeof(SkinHeader) || ((uintptr_t)section & 3))
        return false;
    const SkinHeader *h = (const SkinHeader *)section;
    if (h->bone_count > SKINPOSE_MAX_BONES || h->binding_count > SKINPOSE_MAX_BINDINGS ||
        h->envelope_count > SKINPOSE_MAX_ENVELOPES || h->palette_count != batch_count)
        return false;
    if (!inside(size, h->bones_offset, h->bone_count, sizeof(SkinBone)) ||
        !inside(size, h->bindings_offset, h->binding_count, sizeof(SkinBinding)) ||
        !inside(size, h->envelopes_offset, h->envelope_count, sizeof(SkinEnvelope)) ||
        !inside(size, h->palettes_offset, h->palette_count, sizeof(SkinPalette)))
        return false;
    const SkinBone *bones = (const SkinBone *)(section + h->bones_offset);
    const SkinBinding *bindings = (const SkinBinding *)(section + h->bindings_offset);
    const SkinEnvelope *envelopes = (const SkinEnvelope *)(section + h->envelopes_offset);
    const SkinPalette *palettes = (const SkinPalette *)(section + h->palettes_offset);
    for (int i = 0; i < h->bone_count; i++)
        if (bones[i].parent >= i || bones[i].parent < -1)
            return false; /* parents come first */
    for (int i = 0; i < h->binding_count; i++)
        if (bindings[i].bone >= h->bone_count)
            return false;
    for (int i = 0; i < h->envelope_count; i++) {
        if (envelopes[i].count > 4)
            return false;
        for (int k = 0; k < envelopes[i].count; k++)
            if (envelopes[i].pairs[2 * k] >= h->binding_count)
                return false;
    }
    for (int i = 0; i < h->palette_count; i++) {
        if (palettes[i].count > SKINPOSE_PALETTE)
            return false;
        for (int k = 0; k < palettes[i].count; k++)
            if (palettes[i].envelopes[k] >= h->envelope_count)
                return false;
    }
    skinpose_point(section, view);
    return true;
}

void skinpose_point(const uint8_t *section, SkinView *view)
{
    const SkinHeader *h = (const SkinHeader *)section;
    view->header = h;
    view->bones = (const SkinBone *)(section + h->bones_offset);
    view->bindings = (const SkinBinding *)(section + h->bindings_offset);
    view->envelopes = (const SkinEnvelope *)(section + h->envelopes_offset);
    view->palettes = (const SkinPalette *)(section + h->palettes_offset);
}

void skinpose_mul(const SkinMtx a, const SkinMtx b, SkinMtx out)
{
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 4; j++) {
            float v = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
            out[i][j] = j == 3 ? v + a[i][3] : v;
        }
    }
}

static void load(SkinMtx out, const float m[12])
{
    memcpy(out, m, sizeof(SkinMtx));
}

/* Each binding's post * world * to_bone, then each envelope's weighted sum. */
static void envelopes(const SkinView *view, const SkinMtx *world, SkinMtx *binding,
                      SkinMtx *envelope)
{
    const SkinHeader *h = view->header;
    for (int i = 0; i < h->binding_count; i++) {
        const SkinBinding *b = &view->bindings[i];
        SkinMtx post, to_bone, placed;
        load(post, b->post);
        load(to_bone, b->to_bone);
        skinpose_mul(world[b->bone], to_bone, placed);
        skinpose_mul(post, placed, binding[i]);
    }
    for (int e = 0; e < h->envelope_count; e++) {
        const SkinEnvelope *env = &view->envelopes[e];
        float *out = &envelope[e][0][0];
        memset(out, 0, sizeof(SkinMtx));
        for (int k = 0; k < env->count; k++) {
            const float *m = &binding[env->pairs[2 * k]][0][0];
            float w = (float)env->pairs[2 * k + 1] / (float)SKINPOSE_WEIGHT_UNIT;
            for (int j = 0; j < 12; j++)
                out[j] += m[j] * w;
        }
    }
}

void skinpose_rest(const SkinView *view, SkinMtx *world, SkinMtx *binding, SkinMtx *envelope)
{
    const SkinHeader *h = view->header;
    for (int i = 0; i < h->bone_count; i++) {
        const SkinBone *bone = &view->bones[i];
        if (bone->parent < 0) {
            load(world[i], bone->local);
        } else {
            SkinMtx local;
            load(local, bone->local);
            skinpose_mul(world[bone->parent], local, world[i]);
        }
    }
    envelopes(view, world, binding, envelope);
}

void skinpose_locals(const SkinView *view, SkinMtx *locals)
{
    for (int i = 0; i < view->header->bone_count; i++)
        load(locals[i], view->bones[i].local);
}

void skinpose_posed(const SkinView *view, const SkinMtx *locals, SkinMtx *world, SkinMtx *binding,
                    SkinMtx *envelope)
{
    for (int i = 0; i < view->header->bone_count; i++) {
        int parent = view->bones[i].parent;
        if (parent < 0)
            memcpy(world[i], locals[i], sizeof(SkinMtx));
        else
            skinpose_mul(world[parent], locals[i], world[i]);
    }
    envelopes(view, world, binding, envelope);
}

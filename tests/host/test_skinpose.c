/*
 * test_skinpose.c - a skinned model's matrices (scene/skinpose.c): the same
 * two-bone skin as tools/converter/tests/test_skin.py, and damaged
 * sections refused.
 */
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "scene/skinpose.h"

static int s_failures;

#define CHECK(cond, ...)                                  \
    do {                                                  \
        if (!(cond)) {                                    \
            s_failures++;                                 \
            printf("  FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                          \
            printf("\n");                                 \
        }                                                 \
    } while (0)

/* A section in this machine's byte order: Root, Bone A under it, Bone B at
 * x 100 under A; A's binding as it stands, B's moving back by 100 (bound
 * where it stands); envelopes all A, half and half, all B. */
typedef struct Section {
    SkinHeader header;
    SkinBone bones[3];
    SkinBinding bindings[2];
    SkinEnvelope envelopes[3];
    SkinPalette palettes[2];
} Section;

static void identity(float m[12])
{
    memset(m, 0, 12 * sizeof(float));
    m[0] = m[5] = m[10] = 1.0f;
}

static void make(Section *s)
{
    memset(s, 0, sizeof *s);
    s->header.bone_count = 3;
    s->header.binding_count = 2;
    s->header.envelope_count = 3;
    s->header.palette_count = 2;
    s->header.bones_offset = (uint32_t)offsetof(Section, bones);
    s->header.bindings_offset = (uint32_t)offsetof(Section, bindings);
    s->header.envelopes_offset = (uint32_t)offsetof(Section, envelopes);
    s->header.palettes_offset = (uint32_t)offsetof(Section, palettes);
    s->header.names_offset = (uint32_t)sizeof *s;
    for (int i = 0; i < 3; i++) {
        s->bones[i].parent = (int16_t)(i - 1);
        identity(s->bones[i].local);
    }
    s->bones[2].local[3] = 100.0f;
    for (int i = 0; i < 2; i++) {
        s->bindings[i].bone = (uint16_t)(i + 1);
        identity(s->bindings[i].to_bone);
        identity(s->bindings[i].post);
    }
    s->bindings[1].to_bone[3] = -100.0f;
    s->envelopes[0] = (SkinEnvelope){ .count = 1, .pairs = { 0, 256 } };
    s->envelopes[1] = (SkinEnvelope){ .count = 2, .pairs = { 0, 128, 1, 128 } };
    s->envelopes[2] = (SkinEnvelope){ .count = 1, .pairs = { 1, 256 } };
    s->palettes[0] = (SkinPalette){ .count = 3, .envelopes = { 0, 1, 2 } };
    s->palettes[1].count = 0; /* a batch that isn't skinned */
}

static SkinMtx s_world[SKINPOSE_MAX_BONES], s_binding[SKINPOSE_MAX_BINDINGS],
    s_envelope[SKINPOSE_MAX_ENVELOPES];

static bool near(float a, float b)
{
    return fabsf(a - b) < 1e-4f;
}

static void test_rest_and_a_moved_bone(void)
{
    Section s;
    make(&s);
    SkinView view;
    CHECK(skinpose_view((const uint8_t *)&s, sizeof s, 2, &view), "a good section checks out");
    SkinView pointed;
    skinpose_point((const uint8_t *)&s, &pointed);
    CHECK(memcmp(&pointed, &view, sizeof view) == 0, "pointing finds what checking found");
    skinpose_rest(&view, s_world, s_binding, s_envelope);
    for (int e = 0; e < 3; e++)
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 4; c++)
                CHECK(near(s_envelope[e][r][c], (r == c) ? 1.0f : 0.0f),
                      "envelope %d at rest is the identity ([%d][%d] = %g)", e, r, c,
                      (double)s_envelope[e][r][c]);
    s.bones[2].local[11] += 10.0f; /* bone B up by 10 */
    skinpose_rest(&view, s_world, s_binding, s_envelope);
    CHECK(near(s_envelope[0][2][3], 0.0f), "all-A stays (%g)", (double)s_envelope[0][2][3]);
    CHECK(near(s_envelope[1][2][3], 5.0f), "half and half rises 5 (%g)",
          (double)s_envelope[1][2][3]);
    CHECK(near(s_envelope[2][2][3], 10.0f), "all-B rises 10 (%g)", (double)s_envelope[2][2][3]);
    CHECK(near(s_envelope[2][0][3], 0.0f), "and stays at its x (%g)", (double)s_envelope[2][0][3]);
}

static void test_damage_refused(void)
{
    Section s;
    SkinView view;
    make(&s);
    CHECK(!skinpose_view((const uint8_t *)&s, sizeof s, 3, &view), "a palette per batch");
    make(&s);
    s.bones[1].parent = 2;
    CHECK(!skinpose_view((const uint8_t *)&s, sizeof s, 2, &view), "parents come first");
    make(&s);
    s.bindings[1].bone = 3;
    CHECK(!skinpose_view((const uint8_t *)&s, sizeof s, 2, &view), "a binding's bone in range");
    make(&s);
    s.envelopes[1].pairs[2] = 2;
    CHECK(!skinpose_view((const uint8_t *)&s, sizeof s, 2, &view),
          "an envelope's binding in range");
    make(&s);
    s.envelopes[1].count = 5;
    CHECK(!skinpose_view((const uint8_t *)&s, sizeof s, 2, &view), "at most four bones a vertex");
    make(&s);
    s.palettes[0].count = 11;
    CHECK(!skinpose_view((const uint8_t *)&s, sizeof s, 2, &view), "at most ten matrices a batch");
    make(&s);
    s.palettes[0].envelopes[2] = 3;
    CHECK(!skinpose_view((const uint8_t *)&s, sizeof s, 2, &view), "a palette's envelope in range");
    make(&s);
    CHECK(!skinpose_view((const uint8_t *)&s, (uint32_t)offsetof(Section, palettes), 2, &view),
          "arrays inside the section");
    make(&s);
    s.header.bones_offset += 2;
    CHECK(!skinpose_view((const uint8_t *)&s, sizeof s, 2, &view), "arrays aligned");
    make(&s);
    s.header.bone_count = SKINPOSE_MAX_BONES + 1;
    CHECK(!skinpose_view((const uint8_t *)&s, sizeof s, 2, &view), "within the limits");
}

int main(void)
{
    test_rest_and_a_moved_bone();
    test_damage_refused();
    if (s_failures) {
        printf("test_skinpose: %d failure(s)\n", s_failures);
        return 1;
    }
    printf("test_skinpose: ok\n");
    return 0;
}

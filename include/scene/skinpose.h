/*
 * skinpose.h - a skinned model's matrices (the .gmd's skin section,
 * tools/converter/skin.py; docs/formats.md), for the Wii's matrix palette.
 *
 * A skinned vertex moves by the weighted sum of its bones' matrices, as
 * OpenMW's RigGeometry: each bone binding's post * world * to_bone (column
 * vectors). Each distinct mix of bindings and weights (an envelope) is one
 * matrix, worked out here on the CPU; the GPU then moves each vertex by its
 * envelope's matrix, loaded into one of ten slots per batch
 * (GX_VA_PTNMTXIDX). The same result as OpenMW's, at a few hundred matrix
 * blends a model.
 *
 * The bones stand at rest (their local transforms from the file), or an
 * animation hands in other locals (scene/animkeys.h).
 *
 * Plain C, tested on a PC (tests/host/test_skinpose.c). Memory: none of its
 * own; callers give the matrices' room.
 */
#ifndef GUAR_SCENE_SKINPOSE_H
#define GUAR_SCENE_SKINPOSE_H

#include <stdbool.h>
#include <stdint.h>

#define SKINPOSE_PALETTE       10  /* matrices a batch can use: GX_PNMTX0 to GX_PNMTX9 */
#define SKINPOSE_MAX_BONES     128 /* skeleton nodes a model may have */
#define SKINPOSE_MAX_BINDINGS  256
#define SKINPOSE_MAX_ENVELOPES 512
#define SKINPOSE_WEIGHT_UNIT   256 /* a whole weight */

/* A 3x4 matrix, row-major, column vectors: libogc's Mtx. */
typedef float SkinMtx[3][4];

/* The section's layout, in the file's byte order (big-endian on the Wii). */
typedef struct SkinHeader {
    uint16_t bone_count, binding_count, envelope_count, palette_count;
    uint32_t bones_offset, bindings_offset, envelopes_offset, palettes_offset, names_offset;
    uint8_t reserved[4];
} SkinHeader;

typedef struct SkinBone {
    int16_t parent; /* an earlier bone, or -1 */
    uint16_t name;  /* offset into the names */
    float local[12];
} SkinBone;

typedef struct SkinBinding {
    uint16_t bone;
    uint16_t reserved;
    float to_bone[12];
    float post[12];
} SkinBinding;

typedef struct SkinEnvelope {
    uint8_t count; /* at most 4 */
    uint8_t reserved[3];
    uint16_t pairs[8]; /* (binding, weight in 256ths) each */
} SkinEnvelope;

typedef struct SkinPalette {
    uint8_t count; /* at most SKINPOSE_PALETTE; 0: the batch isn't skinned */
    uint8_t reserved;
    uint16_t envelopes[SKINPOSE_PALETTE];
    uint16_t reserved2;
} SkinPalette;

typedef struct SkinView {
    const SkinHeader *header;
    const SkinBone *bones;
    const SkinBinding *bindings;
    const SkinEnvelope *envelopes;
    const SkinPalette *palettes;
} SkinView;

/* Points view at a skin section of size bytes, for a model with
 * batch_count batches, checking everything indexes inside it (bones'
 * parents come first, bindings' bones, envelopes' bindings, palettes'
 * envelopes) and the counts are within this module's limits. False if
 * not. The section must be 4-byte aligned. */
bool skinpose_view(const uint8_t *section, uint32_t size, uint16_t batch_count, SkinView *view);

/* Points view at a section skinpose_view has already accepted (when the
 * model was loaded), without checking it again: for drawing. */
void skinpose_point(const uint8_t *section, SkinView *view);

/* The envelopes' matrices for the bones at rest: world[] (bone_count) and
 * binding[] (binding_count) are scratch, envelope[] (envelope_count) the
 * result. */
void skinpose_rest(const SkinView *view, SkinMtx *world, SkinMtx *binding, SkinMtx *envelope);

/* Every bone's local transform from the file, into locals[] (bone_count):
 * what an animation then changes (animkeys_pose). */
void skinpose_locals(const SkinView *view, SkinMtx *locals);

/* As skinpose_rest, with these bone locals instead of the file's. */
void skinpose_posed(const SkinView *view, const SkinMtx *locals, SkinMtx *world, SkinMtx *binding,
                    SkinMtx *envelope);

/* a times b, as affine 4x4s (out may not be a or b). */
void skinpose_mul(const SkinMtx a, const SkinMtx b, SkinMtx out);

#endif

#include <string.h>

#include "gfx/texture.h"

/* The .gtx header (docs/formats.md), big-endian like the Wii. */
typedef struct GtxHeader {
    char magic[4];
    u16 version;
    u8 format; /* GX_TF_* */
    u8 levels;
    u16 width;
    u16 height;
    u32 data_size;
    u8 flags;
    u8 reserved[15];
} GtxHeader;

_Static_assert(sizeof(GtxHeader) == 32, "the .gtx header is 32 bytes");

static bool is_pow2(u32 n)
{
    return n && !(n & (n - 1));
}

bool texture_init_gtx(GXTexObj *obj, void *file, size_t size, bool *can_repeat)
{
    const GtxHeader *h = file;
    if (size < sizeof *h || memcmp(h->magic, "GTEX", 4) != 0 || h->version != 1)
        return false;
    if (h->data_size > size - sizeof *h || h->levels == 0 || h->width == 0 || h->height == 0)
        return false;

    u8 *texels = (u8 *)file + sizeof *h;
    bool pow2 = is_pow2(h->width) && is_pow2(h->height);
    bool mipmaps = pow2 && h->levels > 1;
    u8 wrap = pow2 ? GX_REPEAT : GX_CLAMP;
    GX_InitTexObj(obj, texels, h->width, h->height, h->format, wrap, wrap,
                  mipmaps ? GX_TRUE : GX_FALSE);
    if (can_repeat)
        *can_repeat = pow2;
    if (mipmaps)
        GX_InitTexObjLOD(obj, GX_LIN_MIP_LIN, GX_LINEAR, 0.0f, (f32)(h->levels - 1), 0.0f, GX_FALSE,
                         GX_FALSE, GX_ANISO_1);
    return true;
}

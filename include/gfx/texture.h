/*
 * texture.h - .gtx textures (docs/formats.md), written by the converter.
 *
 * The texel data is used in place: load the whole file into a 32-byte-aligned
 * buffer (storage_load() does), and the texture object points into it. The
 * buffer must outlive every draw that uses the texture.
 */
#ifndef GUAR_GFX_TEXTURE_H
#define GUAR_GFX_TEXTURE_H

#include <stddef.h>

#include <gccore.h>

/* Sets up obj for a .gtx file in memory, repeating in both directions and
 * filtered (trilinear when the file has mipmaps). GX can only repeat and
 * mipmap power-of-two sizes; other sizes are clamped, without mipmaps, and
 * can_repeat (optional) is set to false. Returns false if the data isn't a
 * valid .gtx file. */
bool texture_init_gtx(GXTexObj *obj, void *file, size_t size, bool *can_repeat);

#endif

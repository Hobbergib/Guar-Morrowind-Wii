# Guar file formats

Files the converter writes and the engine reads. All numbers are **big-endian**, the Wii's native byte order, so the engine can use them without swapping. Every file starts with a four-letter magic word and a version number, so readers can reject files from other versions.

## `.gtx`: texture

Written by `guarconv texture convert` (`tools/converter/texture.py`).

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Magic `GTEX` |
| 4 | 2 | Version: 1 |
| 6 | 1 | GX texture format: `GX_TF_CMPR` (0x0E), `GX_TF_RGB5A3` (0x05), or `GX_TF_RGB565` (0x04) |
| 7 | 1 | Number of mipmap levels (1 = no mipmaps) |
| 8 | 2 | Width of level 0, in texels |
| 10 | 2 | Height of level 0, in texels |
| 12 | 4 | Size of the texel data in bytes |
| 16 | 1 | Flags: bit 0 = has transparent texels (so draw with alpha test or blending) |
| 17 | 15 | Reserved, zero |
| 32 | … | Texel data |

The header is 32 bytes. If the file is loaded into a 32-byte-aligned buffer, the texel data lands 32-byte aligned too, which GX requires.

The texel data is exactly what GX reads:

- Levels are stored largest first and follow each other directly, down to the last level the file has.
- Each level is split into tiles, stored row by row: 8×8 texels for CMPR, 4×4 for RGB5A3 and RGB565. Every tile is 32 bytes, and each level is padded to whole tiles. The size of the data matches libogc's `GX_GetTexBufferSize(width, height, format, levels > 1, levels)`.
- **CMPR tiles** hold four 8-byte blocks: top-left, top-right, bottom-left, bottom-right. Each block has two RGB565 colors, then four bytes of 2-bit indices, one byte per row, with the leftmost pixel in the top two bits. As in DXT1, when the first color is not greater than the second, index 3 is transparent.
- **RGB5A3 texels:** if the top bit is set, the rest is opaque 5:5:5 RGB; otherwise it's 3-bit alpha followed by 4:4:4 RGB.

To use one on the Wii: `GX_InitTexObj(&obj, data, width, height, format, wrap_s, wrap_t, levels > 1)`, then `GX_InitTexObjLOD` with a maximum LOD of `levels - 1`.

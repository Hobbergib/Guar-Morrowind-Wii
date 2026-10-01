"""Converts DDS textures to Guar's Wii texture files (.gtx).

Morrowind's textures are mostly DDS: DXT1 (opaque, or 1-bit alpha), DXT3 and
DXT5 (smooth alpha), and a few uncompressed ones. The Wii's GPU reads:

* CMPR: the same compression as DXT1, with the data rearranged into 8x8
  tiles and stored big-endian. DXT1 converts to it without any quality loss.
* RGB5A3: 16 bits per texel, either opaque 5:5:5 color or 4:4:4 color with
  3-bit alpha. Used for textures with smooth alpha.
* RGB565: 16-bit opaque color, for uncompressed opaque textures.

DXT3/DXT5 textures (DXT1 color blocks plus separate alpha) also become CMPR
when their alpha allows it, at a quarter of RGB5A3's size:

* Fully opaque: the color blocks carry over exactly.
* Cut-outs (leaves, fences, hair): textures that are solid or invisible
  apart from soft, antialiased edges. The game draws these with an alpha
  test, which makes those edges hard anyway, so CMPR's 1-bit transparency
  mode loses nothing visible. That mode has only three colors per block, so
  texels that used the two in-between colors get the midpoint instead, a
  small color change.

Whether a texture is really drawn with an alpha test or with blending is set
by the models that use it. Until the mesh converter can tell, a texture
counts as a cut-out when few of its texels are partly transparent.

GX layout rules (checked against libogc's GX_GetTexBufferSize):

* Images are stored in tiles, row by row: 8x8 texels for CMPR, 4x4 for the
  16-bit formats. Every tile is 32 bytes.
* Each mipmap level is padded up to whole tiles, and levels follow each other
  directly, down to 1x1.

The .gtx file format is described in docs/formats.md.
"""

from __future__ import annotations

import struct
import zlib
from dataclasses import dataclass, field

# GX texture formats (libogc gx.h).
GX_TF_RGB565 = 0x4
GX_TF_RGB5A3 = 0x5
GX_TF_CMPR = 0xE

GTX_MAGIC = b"GTEX"
GTX_VERSION = 1
GTX_HEADER = struct.Struct(">4sHBBHHIB15x")  # 32 bytes, see docs/formats.md
GTX_FLAG_ALPHA = 0x01

DDS_HEADER = struct.Struct("<7I44x2I4s5I5I")
DDPF_ALPHAPIXELS = 0x1
DDPF_FOURCC = 0x4
DDPF_RGB = 0x40

GX_MAX_SIZE = 1024


class TextureError(Exception):
    pass


# --------------------------------------------------------------------------
# Reading DDS
# --------------------------------------------------------------------------


@dataclass
class DdsImage:
    width: int
    height: int
    format: str  # "DXT1", "DXT3", "DXT5", or "RGBA" (uncompressed, decoded to RGBA8)
    levels: list[bytes]  # mipmap levels, largest first

    def level_size(self, level: int) -> tuple[int, int]:
        return max(1, self.width >> level), max(1, self.height >> level)


def _block_bytes(fmt: str) -> int:
    return 8 if fmt == "DXT1" else 16


def read_dds(data: bytes, name: str = "<dds>") -> DdsImage:
    if data[:4] != b"DDS ":
        raise TextureError(f"{name}: not a DDS file")
    if len(data) < 4 + DDS_HEADER.size:
        raise TextureError(f"{name}: truncated DDS header")
    fields = DDS_HEADER.unpack_from(data, 4)
    _size, _flags, height, width, _pitch, _depth, mip_count = fields[:7]
    _pf_size, pf_flags, fourcc, bits, rmask, gmask, bmask, amask = fields[7:15]
    mip_count = max(1, mip_count)
    offset = 4 + DDS_HEADER.size

    if pf_flags & DDPF_FOURCC:
        fmt = fourcc.decode("ascii", "replace")
        if fmt not in ("DXT1", "DXT3", "DXT5"):
            raise TextureError(f"{name}: unsupported DDS compression {fmt!r}")
    elif pf_flags & DDPF_RGB and bits in (24, 32):
        fmt = "RGBA"
    else:
        raise TextureError(f"{name}: unsupported DDS pixel format (flags {pf_flags:#x})")

    levels = []
    for level in range(mip_count):
        w, h = max(1, width >> level), max(1, height >> level)
        if fmt == "RGBA":
            size = w * h * (bits // 8)
        else:
            size = max(1, (w + 3) // 4) * max(1, (h + 3) // 4) * _block_bytes(fmt)
        chunk = data[offset : offset + size]
        if len(chunk) != size:
            if level == 0:
                raise TextureError(f"{name}: truncated image data")
            break  # keep the complete levels
        if fmt == "RGBA":
            chunk = _unpack_rgb(chunk, bits, rmask, gmask, bmask, amask if pf_flags & 1 else 0)
        levels.append(chunk)
        offset += size

    return DdsImage(width, height, fmt, levels)


def _unpack_rgb(raw: bytes, bits: int, rmask: int, gmask: int, bmask: int, amask: int) -> bytes:
    """Uncompressed DDS pixels (any channel masks) to RGBA8."""
    step = bits // 8

    def channel(value: int, mask: int, default: int) -> int:
        if mask == 0:
            return default
        shift = (mask & -mask).bit_length() - 1
        top = mask >> shift
        return ((value >> shift) & top) * 255 // top

    out = bytearray()
    for i in range(0, len(raw), step):
        v = int.from_bytes(raw[i : i + step], "little")
        out += bytes(
            (
                channel(v, rmask, 0),
                channel(v, gmask, 0),
                channel(v, bmask, 0),
                channel(v, amask, 255),
            )
        )
    return bytes(out)


# --------------------------------------------------------------------------
# Decoding to RGBA8 (for RGB5A3 output, previews, and tests)
# --------------------------------------------------------------------------


def _rgb565(c: int) -> tuple[int, int, int]:
    r, g, b = (c >> 11) & 31, (c >> 5) & 63, c & 31
    return (r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)


def color_palette(
    c0: int, c1: int, four_color: bool, cmpr: bool = False
) -> list[tuple[int, int, int, int]]:
    """The four colors of a DXT1/CMPR block. With c0 <= c1 (and four_color
    false), the third color is the midpoint and the fourth is transparent:
    black in DXT1, the midpoint color on the Wii (as Dolphin's decoder
    shows), which matters for filtering at the edges of cut-outs."""
    r0, g0, b0 = _rgb565(c0)
    r1, g1, b1 = _rgb565(c1)
    if four_color or c0 > c1:
        return [
            (r0, g0, b0, 255),
            (r1, g1, b1, 255),
            ((2 * r0 + r1) // 3, (2 * g0 + g1) // 3, (2 * b0 + b1) // 3, 255),
            ((r0 + 2 * r1) // 3, (g0 + 2 * g1) // 3, (b0 + 2 * b1) // 3, 255),
        ]
    return [
        (r0, g0, b0, 255),
        (r1, g1, b1, 255),
        ((r0 + r1) // 2, (g0 + g1) // 2, (b0 + b1) // 2, 255),
        ((r0 + r1) // 2, (g0 + g1) // 2, (b0 + b1) // 2, 0) if cmpr else (0, 0, 0, 0),
    ]


def _dxt_alpha5(block: bytes) -> list[int]:
    a0, a1 = block[0], block[1]
    if a0 > a1:
        table = [a0, a1] + [((7 - i) * a0 + i * a1) // 7 for i in range(1, 7)]
    else:
        table = [a0, a1] + [((5 - i) * a0 + i * a1) // 5 for i in range(1, 5)] + [0, 255]
    bits = int.from_bytes(block[2:8], "little")
    return [table[(bits >> (3 * i)) & 7] for i in range(16)]


def decode_dxt(fmt: str, data: bytes, width: int, height: int) -> bytes:
    """Decodes one DXT1/3/5 mipmap level to RGBA8, row by row."""
    out = bytearray(width * height * 4)
    bw, bh = max(1, (width + 3) // 4), max(1, (height + 3) // 4)
    size = _block_bytes(fmt)
    for by in range(bh):
        for bx in range(bw):
            block = data[(by * bw + bx) * size : (by * bw + bx + 1) * size]
            alpha = None
            if fmt == "DXT3":
                bits = int.from_bytes(block[:8], "little")
                alpha = [((bits >> (4 * i)) & 15) * 17 for i in range(16)]
                block = block[8:]
            elif fmt == "DXT5":
                alpha = _dxt_alpha5(block[:8])
                block = block[8:]
            c0, c1, idx = struct.unpack("<HHI", block)
            palette = color_palette(c0, c1, four_color=fmt != "DXT1")
            for i in range(16):
                x, y = bx * 4 + i % 4, by * 4 + i // 4
                if x >= width or y >= height:
                    continue
                r, g, b, a = palette[(idx >> (2 * i)) & 3]
                if alpha is not None:
                    a = alpha[i]
                o = (y * width + x) * 4
                out[o : o + 4] = bytes((r, g, b, a))
    return bytes(out)


def level_rgba(image: DdsImage, level: int) -> bytes:
    w, h = image.level_size(level)
    if image.format == "RGBA":
        return image.levels[level]
    return decode_dxt(image.format, image.levels[level], w, h)


# --------------------------------------------------------------------------
# Encoding GX formats
# --------------------------------------------------------------------------


def _reverse_2bit_fields(b: int) -> int:
    """DXT stores pixel 0 of a row in the low bits; CMPR in the high bits."""
    return ((b & 0x03) << 6) | ((b & 0x0C) << 2) | ((b & 0x30) >> 2) | ((b & 0xC0) >> 6)


_REVERSED = bytes(_reverse_2bit_fields(b) for b in range(256))


def dxt1_level_to_cmpr(data: bytes, width: int, height: int) -> bytes:
    """Rearranges one DXT1 level into CMPR tiles. Lossless.

    Each 8x8 tile holds four 4x4 blocks: top-left, top-right, bottom-left,
    bottom-right. Blocks past the image edge (small mip levels) repeat the
    nearest real block.
    """
    bw, bh = max(1, (width + 3) // 4), max(1, (height + 3) // 4)
    tiles_x, tiles_y = (width + 7) // 8, (height + 7) // 8
    out = bytearray()
    for ty in range(tiles_y):
        for tx in range(tiles_x):
            for sy, sx in ((0, 0), (0, 1), (1, 0), (1, 1)):
                bx = min(tx * 2 + sx, bw - 1)
                by = min(ty * 2 + sy, bh - 1)
                block = data[(by * bw + bx) * 8 : (by * bw + bx + 1) * 8]
                c0, c1 = struct.unpack_from("<HH", block)
                out += struct.pack(">HH", c0, c1)
                out += block[4:8].translate(_REVERSED)
    return bytes(out)


# Alpha at or above this counts as solid when making 1-bit cut-outs, the usual
# alpha-test threshold.
CUTOUT_THRESHOLD = 128
# Alpha within this distance of 0 or 255 counts as "clearly solid or clear".
CUTOUT_SLACK = 0x20
# A texture with at most this share of partly transparent texels (its soft
# edges) counts as a cut-out. A first guess: `guarconv texture check` prints
# how the share is spread across the game's textures, to tune it.
CUTOUT_MAX_SOFT = 0.25


def soft_alpha_fraction(rgba: bytes) -> float:
    """The share of texels that are neither clearly solid nor clearly clear."""
    alphas = rgba[3::4]
    soft = sum(1 for a in alphas if CUTOUT_SLACK < a < 255 - CUTOUT_SLACK)
    return soft / max(1, len(alphas))


def alpha_kind(rgba: bytes) -> str:
    """'opaque', 'cutout' (solid or clear apart from soft edges), or 'smooth'."""
    alphas = rgba[3::4]
    if min(alphas) >= 255 - CUTOUT_SLACK:
        return "opaque"
    if soft_alpha_fraction(rgba) <= CUTOUT_MAX_SOFT:
        return "cutout"
    return "smooth"


def dxt_color_blocks_to_dxt1(fmt: str, data: bytes, width: int, height: int) -> bytes:
    """Turns the color part of DXT3/DXT5 blocks into DXT1-style blocks that
    CMPR can store: opaque blocks in 4-color mode (exact), blocks with clear
    texels in 3-color mode with index 3 transparent."""
    bw, bh = max(1, (width + 3) // 4), max(1, (height + 3) // 4)
    out = bytearray()
    for block_index in range(bw * bh):
        block = data[block_index * 16 : block_index * 16 + 16]
        if fmt == "DXT3":
            bits = int.from_bytes(block[:8], "little")
            alpha = [((bits >> (4 * i)) & 15) * 17 for i in range(16)]
        else:
            alpha = _dxt_alpha5(block[:8])
        c0, c1, idx = struct.unpack("<HHI", block[8:16])
        indices = [(idx >> (2 * i)) & 3 for i in range(16)]
        clear = [a < CUTOUT_THRESHOLD for a in alpha]

        if not any(clear):
            # 4-color mode needs c0 > c1. Swapping the endpoints also swaps
            # which index means which color: 0<->1 and 2<->3.
            if c0 < c1:
                c0, c1 = c1, c0
                indices = [i ^ 1 for i in indices]
            elif c0 == c1:
                indices = [0] * 16  # all four colors are the same anyway
        else:
            # 3-color mode needs c0 <= c1. The two in-between colors (2, 3)
            # become the midpoint (2); clear texels use index 3.
            if c0 > c1:
                c0, c1 = c1, c0
                indices = [i ^ 1 if i < 2 else i for i in indices]
            indices = [3 if clear[i] else (2 if indices[i] >= 2 else indices[i]) for i in range(16)]

        packed = 0
        for i, index in enumerate(indices):
            packed |= index << (2 * i)
        out += struct.pack("<HHI", c0, c1, packed)
    return bytes(out)


def _texel_5a3(r: int, g: int, b: int, a: int) -> int:
    if a >= 0xE0:  # opaque enough for the 5:5:5 mode, which has better color
        return 0x8000 | ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3)
    return ((a >> 5) << 12) | ((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4)


def _texel_565(r: int, g: int, b: int, _a: int) -> int:
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def rgba_level_to_16bit(rgba: bytes, width: int, height: int, gx_format: int) -> bytes:
    """Encodes RGBA8 into 4x4 tiles of 16-bit texels (RGB5A3 or RGB565).
    Texels past the image edge repeat the nearest real texel."""
    encode = _texel_5a3 if gx_format == GX_TF_RGB5A3 else _texel_565
    out = bytearray()
    for ty in range((height + 3) // 4):
        for tx in range((width + 3) // 4):
            for y in range(ty * 4, ty * 4 + 4):
                for x in range(tx * 4, tx * 4 + 4):
                    o = (min(y, height - 1) * width + min(x, width - 1)) * 4
                    out += struct.pack(">H", encode(*rgba[o : o + 4]))
    return bytes(out)


def gx_level_size(width: int, height: int, gx_format: int) -> int:
    """Bytes for one level, padded to whole 32-byte tiles."""
    tile_w, tile_h = (8, 8) if gx_format == GX_TF_CMPR else (4, 4)
    return ((width + tile_w - 1) // tile_w) * ((height + tile_h - 1) // tile_h) * 32


# --------------------------------------------------------------------------
# Conversion and the .gtx container
# --------------------------------------------------------------------------


@dataclass
class GxTexture:
    width: int
    height: int
    gx_format: int
    levels: int
    has_alpha: bool
    data: bytes
    # Share of partly transparent texels in the source (not stored in .gtx).
    soft_alpha: float = field(default=0.0, compare=False)

    @property
    def format_name(self) -> str:
        return {GX_TF_CMPR: "CMPR", GX_TF_RGB5A3: "RGB5A3", GX_TF_RGB565: "RGB565"}[self.gx_format]


def _is_pow2(n: int) -> bool:
    return n > 0 and n & (n - 1) == 0


def _dxt1_has_alpha(data: bytes) -> bool:
    """A DXT1 block has 1-bit alpha when c0 <= c1 and some texel uses index 3."""
    for i in range(0, len(data), 8):
        c0, c1, idx = struct.unpack_from("<HHI", data, i)
        if c0 <= c1 and any((idx >> (2 * p)) & 3 == 3 for p in range(16)):
            return True
    return False


def convert(image: DdsImage, max_size: int = 512) -> tuple[GxTexture, list[str]]:
    """Converts a DDS image. Returns the texture and a list of warnings."""
    warnings = []
    if not (_is_pow2(image.width) and _is_pow2(image.height)):
        warnings.append(
            f"size {image.width}x{image.height} is not a power of two; "
            "the Wii can't mipmap or repeat it"
        )

    # Cap the size by skipping the largest levels, when smaller ones exist.
    max_size = min(max_size, GX_MAX_SIZE)
    first = 0
    while max(image.level_size(first)) > max_size and first + 1 < len(image.levels):
        first += 1
    width, height = image.level_size(first)
    if max(width, height) > max_size:
        warnings.append(f"{width}x{height} is over the {max_size} cap and has no smaller mipmaps")
    elif first:
        warnings.append(
            f"reduced from {image.width}x{image.height} to {width}x{height} (--max-size {max_size})"
        )

    levels = range(first, len(image.levels))
    kind = None  # for DXT3/DXT5: can it be CMPR?
    soft = 0.0
    if image.format != "DXT1":
        top = level_rgba(image, first)
        soft = soft_alpha_fraction(top)
        if image.format in ("DXT3", "DXT5"):
            kind = alpha_kind(top)

    if image.format == "DXT1":
        gx_format = GX_TF_CMPR
        has_alpha = _dxt1_has_alpha(image.levels[first])
        chunks = [dxt1_level_to_cmpr(image.levels[i], *image.level_size(i)) for i in levels]
    elif kind in ("opaque", "cutout"):
        gx_format = GX_TF_CMPR
        has_alpha = kind == "cutout"
        chunks = []
        for i in levels:
            w, h = image.level_size(i)
            blocks = dxt_color_blocks_to_dxt1(image.format, image.levels[i], w, h)
            chunks.append(dxt1_level_to_cmpr(blocks, w, h))
    else:
        rgbas = [level_rgba(image, i) for i in levels]
        has_alpha = any(a != 255 for a in rgbas[0][3::4])
        gx_format = GX_TF_RGB5A3 if has_alpha else GX_TF_RGB565
        chunks = [
            rgba_level_to_16bit(rgba, *image.level_size(i), gx_format)
            for rgba, i in zip(rgbas, levels)
        ]

    tex = GxTexture(width, height, gx_format, len(chunks), has_alpha, b"".join(chunks), soft)
    return tex, warnings


def write_gtx(tex: GxTexture) -> bytes:
    flags = GTX_FLAG_ALPHA if tex.has_alpha else 0
    header = GTX_HEADER.pack(
        GTX_MAGIC,
        GTX_VERSION,
        tex.gx_format,
        tex.levels,
        tex.width,
        tex.height,
        len(tex.data),
        flags,
    )
    return header + tex.data


def read_gtx(data: bytes, name: str = "<gtx>") -> GxTexture:
    if len(data) < GTX_HEADER.size or data[:4] != GTX_MAGIC:
        raise TextureError(f"{name}: not a .gtx file")
    magic, version, fmt, levels, width, height, size, flags = GTX_HEADER.unpack_from(data)
    if version != GTX_VERSION:
        raise TextureError(f"{name}: unsupported .gtx version {version}")
    body = data[GTX_HEADER.size : GTX_HEADER.size + size]
    if len(body) != size:
        raise TextureError(f"{name}: truncated .gtx data")
    return GxTexture(width, height, fmt, levels, bool(flags & GTX_FLAG_ALPHA), body)


# --------------------------------------------------------------------------
# Decoding GX formats (previews and tests)
# --------------------------------------------------------------------------


def decode_gx_level(tex: GxTexture, level: int = 0) -> tuple[int, int, bytes]:
    """Decodes one level of a GX texture back to RGBA8."""
    offset = 0
    for i in range(level):
        w, h = max(1, tex.width >> i), max(1, tex.height >> i)
        offset += gx_level_size(w, h, tex.gx_format)
    width, height = max(1, tex.width >> level), max(1, tex.height >> level)
    data = tex.data[offset:]
    out = bytearray(width * height * 4)

    def put(x: int, y: int, rgba: tuple[int, int, int, int]) -> None:
        if x < width and y < height:
            o = (y * width + x) * 4
            out[o : o + 4] = bytes(rgba)

    pos = 0
    if tex.gx_format == GX_TF_CMPR:
        for ty in range((height + 7) // 8):
            for tx in range((width + 7) // 8):
                for sy, sx in ((0, 0), (0, 1), (1, 0), (1, 1)):
                    c0, c1 = struct.unpack_from(">HH", data, pos)
                    rows = data[pos + 4 : pos + 8]
                    palette = color_palette(c0, c1, four_color=False, cmpr=True)
                    for py in range(4):
                        for px in range(4):
                            index = (rows[py] >> (6 - 2 * px)) & 3
                            put(tx * 8 + sx * 4 + px, ty * 8 + sy * 4 + py, palette[index])
                    pos += 8
    else:
        for ty in range((height + 3) // 4):
            for tx in range((width + 3) // 4):
                for py in range(4):
                    for px in range(4):
                        (v,) = struct.unpack_from(">H", data, pos)
                        pos += 2
                        if tex.gx_format == GX_TF_RGB565:
                            put(tx * 4 + px, ty * 4 + py, (*_rgb565(v), 255))
                        elif v & 0x8000:
                            r, g, b = (v >> 10) & 31, (v >> 5) & 31, v & 31
                            put(
                                tx * 4 + px,
                                ty * 4 + py,
                                (
                                    (r << 3) | (r >> 2),
                                    (g << 3) | (g >> 2),
                                    (b << 3) | (b >> 2),
                                    255,
                                ),
                            )
                        else:
                            a, r, g, b = (v >> 12) & 7, (v >> 8) & 15, (v >> 4) & 15, v & 15
                            put(
                                tx * 4 + px,
                                ty * 4 + py,
                                (r * 17, g * 17, b * 17, (a << 5) | (a << 2) | (a >> 1)),
                            )
    return width, height, bytes(out)


def write_png(width: int, height: int, rgba: bytes) -> bytes:
    """A minimal RGBA PNG writer, so previews need no extra packages."""

    def chunk(kind: bytes, body: bytes) -> bytes:
        return (
            struct.pack(">I", len(body))
            + kind
            + body
            + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)
        )

    rows = b"".join(b"\0" + rgba[y * width * 4 : (y + 1) * width * 4] for y in range(height))
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(rows, 9))
        + chunk(b"IEND", b"")
    )

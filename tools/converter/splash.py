"""The loading screen's splash pictures: splash/*.gtx in the pack.

OpenMW's LoadingScreen (apps/openmw/mwgui/loadingscreen.cpp, findSplashScreens)
takes every file under splash/ in the VFS (loose folders and archives) with an
image extension (tga, dds, ktx, png, bmp, jpeg, jpg), and shows a random one
while a game loads, changing it every 5 seconds. The game's are
Data Files/Splash/Splash_*.tga: 1024 x 1024, 24-bit, uncompressed, which
OpenMW shows at 4:3 ("the Morrowind splash screens are 1024x1024, but should
be displayed as 4:3"), letterboxed with black on a screen of another shape
(BackgroundImage::adjustSize; Settings gui stretch menu background is off).

The Wii shows it on its 640 x 480 canvas, so the converter makes each one
exactly that: 640 x 480 RGB565 (600 KB), one texel a pixel, averaged down from
the source over the area each texel covers. RGB565 keeps the paintings' smooth
shading, which CMPR's 4x4 blocks would break up; only one is in memory at a
time (ui/loadscreen.c). The size isn't a power of two, which GX draws without
mipmaps or repeating, as the picture needs neither.

TGA (the game's) and DDS convert; the other extensions OpenMW reads (ktx, png,
bmp, jpeg) are left out with a note, as the converter reads no such pictures.
"""

from __future__ import annotations

import struct

import texture

SPLASH_DIR = "splash\\"  # the VFS's names, as bsa.normalize_name makes them
SUPPORTED = ("tga", "dds", "ktx", "png", "bmp", "jpeg", "jpg")  # OpenMW's
CONVERTED = ("tga", "dds")
LIST_NAME = "pack/splash.txt"  # the pack names, one a line
WIDTH, HEIGHT = 640, 480


class SplashError(ValueError):
    pass


def extension(name: str) -> str:
    dot = name.rfind(".")
    return name[dot + 1 :].lower() if dot >= 0 and "\\" not in name[dot:] else ""


def find(names: list[str]) -> list[str]:
    """The VFS names OpenMW takes as splash screens, sorted: under splash/
    (at any depth, VFS::getRecursiveDirectoryIterator) with an image
    extension."""
    return sorted(n for n in names if n.startswith(SPLASH_DIR) and extension(n) in SUPPORTED)


def pack_name(vfs_name: str) -> str:
    """splash\\splash_netch.tga -> splash/splash_netch.gtx"""
    stem = vfs_name.replace("\\", "/")
    return stem[: stem.rfind(".")] + ".gtx"


def pack_names(vfs_names: list[str]) -> list[str]:
    """pack_name for each, but a picture whose name without its extension
    another one shares (a mod's .dds beside the game's .tga) keeps its
    extension: splash/splash_netch.tga.gtx. OpenMW lists both."""
    plain = [pack_name(n) for n in vfs_names]
    return [
        n.replace("\\", "/") + ".gtx" if plain.count(p) > 1 else p for n, p in zip(vfs_names, plain)
    ]


# --------------------------------------------------------------------------
# Reading pictures
# --------------------------------------------------------------------------


def read_tga(data: bytes) -> tuple[int, int, bytes]:
    """A TGA as (width, height, RGBA rows, top first). True-colour (types 2
    and 10, RLE) at 24 or 32 bits and greyscale (3 and 11) at 8 bits: what
    image editors write for pictures like these."""
    if len(data) < 18:
        raise SplashError("too short for a TGA")
    id_len, cmap_type, kind = data[0], data[1], data[2]
    cmap_len, cmap_bits = struct.unpack_from("<H", data, 5)[0], data[7]
    width, height, bits, desc = struct.unpack_from("<HHBB", data, 12)
    if cmap_type != 0 or kind not in (2, 3, 10, 11):
        raise SplashError(f"TGA type {kind} (colour map {cmap_type}) isn't read")
    grey = kind in (3, 11)
    if (grey and bits != 8) or (not grey and bits not in (24, 32)):
        raise SplashError(f"TGA type {kind} at {bits} bits isn't read")
    if width == 0 or height == 0:
        raise SplashError("TGA of no size")
    at = 18 + id_len + cmap_len * ((cmap_bits + 7) // 8)
    step = bits // 8
    count = width * height
    if kind in (2, 3):
        raw = data[at : at + count * step]
    else:  # RLE: a header byte, then one pixel repeated or that many raw
        out = bytearray()
        while len(out) < count * step:
            if at >= len(data):
                raise SplashError("TGA's compressed pixels end early")
            head = data[at]
            at += 1
            n = (head & 0x7F) + 1
            if head & 0x80:
                out += data[at : at + step] * n
                at += step
            else:
                out += data[at : at + n * step]
                at += n * step
        raw = bytes(out[: count * step])
    if len(raw) < count * step:
        raise SplashError("TGA's pixels end early")
    rgba = bytearray(count * 4)
    if grey:
        rgba[0::4] = rgba[1::4] = rgba[2::4] = raw
        rgba[3::4] = b"\xff" * count
    else:  # stored BGR(A)
        rgba[0::4] = raw[2::step]
        rgba[1::4] = raw[1::step]
        rgba[2::4] = raw[0::step]
        rgba[3::4] = raw[3::step] if step == 4 else b"\xff" * count
    if not desc & 0x20:  # rows stored bottom first, the usual way
        row = width * 4
        rgba = b"".join(rgba[y * row : (y + 1) * row] for y in range(height - 1, -1, -1))
    if desc & 0x10:  # right to left
        row = width * 4
        rgba = b"".join(
            b"".join(rgba[y * row + x * 4 : y * row + x * 4 + 4] for x in range(width - 1, -1, -1))
            for y in range(height)
        )
    return width, height, bytes(rgba)


def read_picture(name: str, data: bytes) -> tuple[int, int, bytes]:
    ext = extension(name)
    if ext == "tga":
        return read_tga(data)
    if ext == "dds":
        try:
            image = texture.read_dds(data, name)
        except texture.TextureError as e:
            raise SplashError(str(e)) from e
        return image.width, image.height, texture.level_rgba(image, 0)
    raise SplashError(f".{ext} pictures aren't read (only TGA and DDS)")


# --------------------------------------------------------------------------
# Resizing and encoding
# --------------------------------------------------------------------------


def _area_weights(src: int, dst: int) -> list[list[tuple[int, float]]]:
    """For each of dst texels across, the source texels it covers and how
    much of each (weights adding up to 1): an average over its area."""
    scale = src / dst
    out = []
    for i in range(dst):
        a, b = i * scale, (i + 1) * scale
        taps = []
        j = int(a)
        while j < b and j < src:
            cover = min(b, j + 1) - max(a, j)
            if cover > 1e-9:
                taps.append((j, cover / scale))
            j += 1
        out.append(taps)
    return out


def resize(width: int, height: int, rgb: bytes, to_w: int, to_h: int) -> bytes:
    """RGBA rows to RGB rows of to_w x to_h, each texel the average of the
    source area it covers (larger or smaller). Alpha is dropped: a splash is
    opaque, as OpenMW draws it."""
    cols = _area_weights(width, to_w)
    rows = _area_weights(height, to_h)
    # Across first, each channel on its own: rows of to_w floats.
    planes = []
    for c in range(3):
        plane = []
        for y in range(height):
            src = rgb[y * width * 4 + c : (y + 1) * width * 4 : 4]
            plane.append([sum(src[j] * w for j, w in taps) for taps in cols])
        planes.append(plane)
    out = bytearray(to_w * to_h * 3)
    for y, taps in enumerate(rows):
        for c in range(3):
            plane = planes[c]
            line = [0.0] * to_w
            for j, w in taps:
                src = plane[j]
                line = [acc + v * w for acc, v in zip(line, src)]
            out[y * to_w * 3 + c : (y + 1) * to_w * 3 : 3] = bytes(
                min(255, int(v + 0.5)) for v in line
            )
    return bytes(out)


def rgb565_tiles(rgb: bytes, width: int, height: int) -> bytes:
    """RGB rows as GX's RGB565: 4x4 tiles of big-endian texels, row by row
    (width and height multiples of 4)."""
    texels = [
        ((rgb[i] >> 3) << 11) | ((rgb[i + 1] >> 2) << 5) | (rgb[i + 2] >> 3)
        for i in range(0, width * height * 3, 3)
    ]
    out = bytearray()
    for ty in range(0, height, 4):
        for tx in range(0, width, 4):
            for y in range(ty, ty + 4):
                o = y * width + tx
                out += struct.pack(">4H", *texels[o : o + 4])
    return bytes(out)


def convert(name: str, data: bytes) -> bytes:
    """A picture's bytes to the pack's .gtx: 640 x 480 RGB565, one level."""
    width, height, rgba = read_picture(name, data)
    rgb = resize(width, height, rgba, WIDTH, HEIGHT)
    tex = texture.GxTexture(
        WIDTH, HEIGHT, texture.GX_TF_RGB565, 1, False, rgb565_tiles(rgb, WIDTH, HEIGHT)
    )
    return texture.write_gtx(tex)


def splash_list(pack_names: list[str]) -> bytes:
    return "".join(n + "\n" for n in pack_names).encode("utf-8")

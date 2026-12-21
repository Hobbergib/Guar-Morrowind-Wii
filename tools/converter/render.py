"""A small software renderer for .gmd models, for previews and tests.

It draws a converted model from its decoded display lists, the same data the
Wii reads, so a preview shows what the converter actually wrote: quantized
positions, normals, texture coordinates, materials, and alpha settings. It
is slow (pure Python) and simple: one light, nearest-texel sampling, no
mipmaps. Good enough to check a model by eye.

Morrowind is Z-up. The camera looks at the model from the front-right and a
little above, like the editor's default view.
"""

from __future__ import annotations

import math
from typing import Callable

import skin
from mesh import (
    ATTR_COLOR,
    ATTR_MATRIX,
    ATTR_NORMAL,
    ATTR_UV,
    RENDER_NO_DEPTH_WRITE,
    RENDER_TWO_SIDED,
    GxModel,
)

BACKGROUND = (64, 72, 88)
LIGHT = (0.4, -0.6, 0.7)  # toward the light, model space
AMBIENT = 0.45


def _normalize(v):
    n = math.sqrt(sum(c * c for c in v)) or 1.0
    return tuple(c / n for c in v)


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


class Texture:
    def __init__(self, width: int, height: int, rgba: bytes, clamp: int) -> None:
        self.width, self.height, self.rgba = width, height, rgba
        # NiTexturingProperty clamp modes: bit 1 wraps S, bit 0 wraps T.
        self.wrap_s, self.wrap_t = bool(clamp & 2), bool(clamp & 1)

    def sample(self, s: float, t: float) -> tuple[int, int, int, int]:
        x = s * self.width
        y = t * self.height
        x = int(math.floor(x)) % self.width if self.wrap_s else min(max(int(x), 0), self.width - 1)
        y = (
            int(math.floor(y)) % self.height
            if self.wrap_t
            else min(max(int(y), 0), self.height - 1)
        )
        i = 4 * (y * self.width + x)
        return self.rgba[i], self.rgba[i + 1], self.rgba[i + 2], self.rgba[i + 3]


def render(
    model: GxModel,
    width: int,
    height: int,
    load_texture: Callable[[str], tuple[int, int, bytes] | None] = lambda name: None,
    eye_dir: tuple[float, float, float] = (0.55, -1.0, 0.45),
) -> bytes:
    """Renders the model to RGBA8. load_texture returns (width, height,
    rgba) for a texture name, or None to draw it untextured. eye_dir: where
    the eye is from the model's center (actors face +y: (0.4, 1, 0.3) sees
    their front)."""
    center = model.center
    radius = model.radius or 1.0
    eye_dir = _normalize(eye_dir)
    eye = tuple(center[k] + eye_dir[k] * radius * 2.6 for k in range(3))
    forward = _normalize(_sub(center, eye))
    right = _normalize(_cross(forward, (0.0, 0.0, 1.0)))
    up = _cross(right, forward)
    focal = 0.5 * height / math.tan(math.radians(25))
    light = _normalize(LIGHT)

    color = bytearray(bytes(BACKGROUND) + b"\xff") * (width * height)
    depth = [math.inf] * (width * height)

    positions = [tuple(center[k] + p[k] * model.scale for k in range(3)) for p in model.positions]
    # Skinned batches: each corner moved by its envelope, at rest (skin.py).
    envelopes = []
    if model.skin is not None:
        data = (
            model.skin
            if isinstance(model.skin, dict)
            else skin.unpack_skin(skin.pack_skin(model.skin))
        )
        envelopes = skin.envelope_matrices(data)
    uv_one = float(1 << model.uv_frac)

    for batch in model.batches:
        mat = batch.material
        tex = None
        if mat.texture is not None:
            loaded = load_texture(mat.texture)
            if loaded is not None:
                tex = Texture(*loaded, mat.clamp)
        alpha_test = bool(mat.alpha_flags & 0x200)
        blend = bool(mat.alpha_flags & 1)
        threshold = mat.alpha_threshold
        two_sided = bool(mat.render_flags & RENDER_TWO_SIDED)
        # Same rule as the engine (scene/model.c): purely blended batches
        # don't write depth until blended batches are sorted.
        depth_write = not (mat.render_flags & RENDER_NO_DEPTH_WRITE) and not (
            blend and not alpha_test
        )
        has_n = bool(batch.attributes & ATTR_NORMAL)
        has_c = bool(batch.attributes & ATTR_COLOR)
        has_uv = bool(batch.attributes & ATTR_UV)
        diffuse = mat.diffuse

        matrix = bool(batch.attributes & ATTR_MATRIX)
        first = 1 if matrix else 0  # where the position index is

        def posed(c, matrix=matrix, palette=batch.palette):
            p = positions[c[1] if matrix else c[0]]
            return skin.apply(envelopes[palette[c[0] // 3]], p) if matrix else p

        for t in range(0, len(batch.indices), 3):
            corners = batch.indices[t : t + 3]
            world = [posed(c) for c in corners]
            face = _cross(_sub(world[1], world[0]), _sub(world[2], world[0]))
            if not two_sided and _dot(face, _sub(eye, world[0])) <= 0:
                continue  # back face: counterclockwise is the front

            screen = []
            for p in world:
                d = _sub(p, eye)
                z = _dot(d, forward)
                if z <= 1e-3:
                    break
                screen.append(
                    (
                        width / 2 + focal * _dot(d, right) / z,
                        height / 2 - focal * _dot(d, up) / z,
                        z,
                    )
                )
            if len(screen) < 3:
                continue

            # Per-corner attributes: shade, color, texture coordinates.
            attrs = []
            for c in corners:
                k = first + 1
                if has_n:
                    n = model.normals[c[k]]
                    if matrix:  # turned by the envelope, without its translation
                        m = envelopes[batch.palette[c[0] // 3]]
                        n = tuple(
                            m[4 * i] * n[0] + m[4 * i + 1] * n[1] + m[4 * i + 2] * n[2]
                            for i in range(3)
                        )
                    k += 1
                    shade = AMBIENT + (1 - AMBIENT) * abs(_dot(_normalize(n), light))
                else:
                    shade = AMBIENT + (1 - AMBIENT) * abs(_dot(_normalize(face), light))
                if has_c:
                    vc = model.colors[c[k]]
                    k += 1
                    rgba = (vc[0] / 255, vc[1] / 255, vc[2] / 255, vc[3] / 255)
                else:
                    rgba = diffuse
                st = (0.0, 0.0)
                if has_uv:
                    u, v = model.uvs[c[k]]
                    st = (u / uv_one, v / uv_one)
                attrs.append((shade, rgba, st))

            (x0, y0, z0), (x1, y1, z1), (x2, y2, z2) = screen
            area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
            if abs(area) < 1e-9:
                continue
            min_x = max(int(min(x0, x1, x2)), 0)
            max_x = min(int(max(x0, x1, x2)) + 1, width - 1)
            min_y = max(int(min(y0, y1, y2)), 0)
            max_y = min(int(max(y0, y1, y2)) + 1, height - 1)
            iz = (1 / z0, 1 / z1, 1 / z2)
            for py in range(min_y, max_y + 1):
                cy = py + 0.5
                for px in range(min_x, max_x + 1):
                    cx = px + 0.5
                    w0 = ((x1 - cx) * (y2 - cy) - (x2 - cx) * (y1 - cy)) / area
                    w1 = ((x2 - cx) * (y0 - cy) - (x0 - cx) * (y2 - cy)) / area
                    w2 = 1 - w0 - w1
                    if w0 < 0 or w1 < 0 or w2 < 0:
                        continue
                    # Perspective-correct weights.
                    p0, p1, p2 = w0 * iz[0], w1 * iz[1], w2 * iz[2]
                    inv = 1 / (p0 + p1 + p2)
                    z = inv
                    i = py * width + px
                    if z >= depth[i]:
                        continue
                    p0, p1, p2 = p0 * inv, p1 * inv, p2 * inv
                    shade = p0 * attrs[0][0] + p1 * attrs[1][0] + p2 * attrs[2][0]
                    rgba = [
                        p0 * attrs[0][1][k] + p1 * attrs[1][1][k] + p2 * attrs[2][1][k]
                        for k in range(4)
                    ]
                    if tex is not None:
                        s = p0 * attrs[0][2][0] + p1 * attrs[1][2][0] + p2 * attrs[2][2][0]
                        tt = p0 * attrs[0][2][1] + p1 * attrs[1][2][1] + p2 * attrs[2][2][1]
                        texel = tex.sample(s, tt)
                        rgba = [rgba[k] * texel[k] / 255 for k in range(4)]
                    alpha = rgba[3]
                    if alpha_test and alpha * 255 < threshold:
                        continue
                    r, g, b = (min(255, int(rgba[k] * shade * 255)) for k in range(3))
                    o = 4 * i
                    if blend:
                        a = max(0.0, min(1.0, alpha))
                        r = int(r * a + color[o] * (1 - a))
                        g = int(g * a + color[o + 1] * (1 - a))
                        b = int(b * a + color[o + 2] * (1 - a))
                    if depth_write:
                        depth[i] = z
                    color[o : o + 3] = bytes((r, g, b))
    return bytes(color)

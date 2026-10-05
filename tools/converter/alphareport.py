"""budget --cell X Y --alpha: the see-through batches of a place's models.

For each model batch with an alpha property, how the Wii draws it
(scene/model.c): alpha-tested batches in the solid pass, not blended
(render.blend_cutouts), writing depth; blended-only ones late, without
depth writes. And for its texture, level by level, the share of texels
the alpha test lets through and how bright those are: a distant level
that shows much more, or paler, than the full-size one shows up as blocks
or halos at a distance.
"""

from __future__ import annotations

from mesh import NO_TEXTURE, RENDER_NO_DEPTH_WRITE, RENDER_TWO_SIDED, read_gmd
from texture import decode_gx_level, read_gtx

ALPHA_BLEND = 0x0001
ALPHA_TEST = 0x0200
TEST_FUNCTIONS = ["ALWAYS", "LESS", "EQUAL", "LEQUAL", "GREATER", "NOTEQUAL", "GEQUAL", "NEVER"]
BLEND_FACTORS = [
    "ONE", "ZERO", "SRC_COLOR", "INV_SRC_COLOR", "DST_COLOR", "INV_DST_COLOR",
    "SRC_ALPHA", "INV_SRC_ALPHA", "DST_ALPHA", "INV_DST_ALPHA", "SRC_ALPHA_SATURATE",
]  # fmt: skip


def passes(function: int, alpha: int, threshold: int) -> bool:
    """NiAlphaProperty's test (TEST_FUNCTIONS order)."""
    return [
        True,
        alpha < threshold,
        alpha == threshold,
        alpha <= threshold,
        alpha > threshold,
        alpha != threshold,
        alpha >= threshold,
        False,
    ][function]


def level_stats(rgba: bytes, function: int | None, threshold: int) -> tuple[float, float]:
    """(share of texels shown, mean brightness 0-1 of those). Without a
    test, texels count as shown by their alpha (blending)."""
    shown = weight = luma = 0.0
    for i in range(0, len(rgba), 4):
        r, g, b, a = rgba[i], rgba[i + 1], rgba[i + 2], rgba[i + 3]
        if function is None:
            w = a / 255
        else:
            w = 1.0 if passes(function, a, threshold) else 0.0
        shown += w
        weight += w
        luma += w * (0.2126 * r + 0.7152 * g + 0.0722 * b) / 255
    texels = len(rgba) // 4
    return (shown / texels if texels else 0.0), (luma / weight if weight else 0.0)


def describe(flags: int, threshold: int, render: int) -> tuple[str, str]:
    """(the alpha settings, how the Wii draws it)."""
    parts = []
    test = bool(flags & ALPHA_TEST)
    blend = bool(flags & ALPHA_BLEND)
    if blend:
        parts.append(f"blend {BLEND_FACTORS[(flags >> 1) & 15]}/{BLEND_FACTORS[(flags >> 5) & 15]}")
    if test:
        parts.append(f"test {TEST_FUNCTIONS[(flags >> 10) & 7]} {threshold}")
    if render & RENDER_TWO_SIDED:
        parts.append("two-sided")
    if test:
        how = "solid pass, tested" + (" (blended with render.blend_cutouts)" if blend else "")
    elif blend:
        how = "late pass, blended, no depth writes"
    else:
        how = "solid pass"
    if render & RENDER_NO_DEPTH_WRITE and "no depth writes" not in how:
        how += ", no depth writes"
    return ", ".join(parts) or "none", how


def report(reader, rows, top: int) -> list[str]:
    """Lines for the see-through batches among rows ((model, copies, cost),
    the most triangles first), at most top models."""
    lines = []
    shown_models = 0
    seen_textures: dict[tuple, str] = {}
    for name, count, _cost in rows:
        model = read_gmd(reader.read(name), name)
        batches = [b for b in model.batches if b.material.alpha_flags & (ALPHA_BLEND | ALPHA_TEST)]
        if not batches:
            continue
        shown_models += 1
        if shown_models > top:
            continue
        lines.append(f"  {name} ({count} copies)")
        for b in batches:
            m = b.material
            settings, how = describe(m.alpha_flags, m.alpha_threshold, m.render_flags)
            tex_name = model.textures[b.texture_index] if b.texture_index != NO_TEXTURE else None
            lines.append(
                f"    {b.triangle_count * count} triangles, {tex_name or 'no texture'}: "
                f"{settings}; {how}"
            )
            if not tex_name or reader.find(tex_name) is None:
                continue
            function = (m.alpha_flags >> 10) & 7 if m.alpha_flags & ALPHA_TEST else None
            key = (tex_name, function, m.alpha_threshold)
            if key not in seen_textures:
                tex = read_gtx(reader.read(tex_name), tex_name)
                levels = []
                for level in range(tex.levels):
                    w, _h, rgba = decode_gx_level(tex, level)
                    shown, bright = level_stats(rgba, function, m.alpha_threshold)
                    levels.append(f"{w}: {shown:.0%} {bright:.2f}")
                kind = tex.format_name + (" cut-out" if tex.format_name == "CMPR" else "")
                seen_textures[key] = (
                    f"      {kind}; by level (width: texels shown, their brightness): "
                    + ", ".join(levels)
                )
            lines.append(seen_textures[key])
    if shown_models > top:
        lines.append(
            f"  {shown_models - top} more models with see-through parts (--top shows more)"
        )
    if not lines:
        lines.append("  none")
    return lines

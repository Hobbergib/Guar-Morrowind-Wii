"""The order Bullet meets a mesh's triangles in.

OpenMW gives each shape of a model a btBvhTriangleMeshShape, whose tree of
boxes (btOptimizedBvh, btQuantizedBvh::buildTree) says in which order a
moving body is tried against its triangles. When it meets two at once (an
edge they share, a floor made of two), the last one tried counts, so the
order is part of how a body moves. This is that tree, worked out as Bullet
works it out, in doubles (as OpenMW builds Bullet), step by step: a middle
exactly on the splitting value is common in models made on a grid, so every
rounding counts.

A tree is a triangle's number, or a pair of trees: what Bullet goes through
first, then the rest.
"""

from __future__ import annotations

STEPS = 65533.0  # btQuantizedBvh::setQuantizationValues
MARGIN = 1.0  # its quantizationMargin
THIN = 0.002  # QuantizedNodeTriangleCallback's MIN_AABB_DIMENSION


def _axis_middles(lows: list[float], highs: list[float]) -> list[float]:
    """The middles of the triangles' boxes along one axis, as the tree sees
    them: from 16-bit steps over the whole mesh's box."""
    # setQuantizationValues
    lo, hi = min(lows) - MARGIN, max(highs) + MARGIN
    per = STEPS / (hi - lo)
    lo = min(lo, float(int((lo - lo) * per) & 0xFFFE) / per + lo - MARGIN)
    per = STEPS / (hi - lo)
    hi = max(hi, float(int((hi - lo) * per + 1.0) | 1) / per + lo + MARGIN)
    per = STEPS / (hi - lo)
    out = []
    for a, b in zip(lows, highs):
        if b - a < THIN:
            b += THIN / 2
            a -= THIN / 2
        low = float(int((a - lo) * per) & 0xFFFE) / per + lo
        high = float((int((b - lo) * per + 1.0) | 1) & 0xFFFF) / per + lo
        out.append(0.5 * (high + low))
    return out


def bullet_tree(triangles: list[tuple]):
    """The tree of a mesh's triangles (three corners each), or None."""
    if not triangles:
        return None
    middles = []
    for k in range(3):
        lows = [min(a[k], b[k], c[k]) for a, b, c in triangles]
        highs = [max(a[k], b[k], c[k]) for a, b, c in triangles]
        middles.append(_axis_middles(lows, highs))
    order = list(range(len(triangles)))

    def build(start: int, end: int):
        count = end - start
        if count == 1:
            return order[start]
        items = order[start:end]
        # calcSplittingAxis: the axis the middles vary most along. Added up
        # one by one: Python's sum() rounds better than Bullet does.
        means, variances = [], []
        for axis in middles:
            total = 0.0
            for i in items:
                total += axis[i]
            mean = total * (1.0 / count)
            total = 0.0
            for i in items:
                d = axis[i] - mean
                total += d * d
            means.append(mean)
            variances.append(total * (1.0 / (count - 1.0)))
        x, y, z = variances
        k = (2 if y < z else 1) if x < y else (2 if x < z else 0)  # btVector3::maxAxis
        # sortAndCalcSplittingIndex: those past the mean first
        axis, mean, split = middles[k], means[k], start
        for i in range(start, end):
            if axis[order[i]] > mean:
                order[i], order[split] = order[split], order[i]
                split += 1
        third = count // 3
        if split <= start + third or split >= end - 1 - third:
            split = start + (count >> 1)
        return build(start, split), build(split, end)

    return build(0, len(order))


def leaves(tree) -> list[int]:
    """A tree's triangles, in order."""
    out, stack = [], [tree]
    while stack:
        t = stack.pop()
        if isinstance(t, tuple):
            stack.append(t[1])
            stack.append(t[0])
        else:
            out.append(t)
    return out


def renumber(tree, number):
    """The tree with each triangle i as number(i), those it gives None for
    left out; None if none is left."""
    if not isinstance(tree, tuple):
        return number(tree)
    first, rest = renumber(tree[0], number), renumber(tree[1], number)
    if first is None:
        return rest
    return first if rest is None else (first, rest)

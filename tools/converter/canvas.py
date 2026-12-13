"""A canvas of Guar's own for one painting in the game, chosen by pack build.

pick() chooses the painting: a model named for a painting or portrait (else
a tapestry, else a banner) placed once in the whole game, inside an
ordinary building (not an interior that behaves like an exterior, as
Mournhold's squares do), with an opaque texture no other model uses (its
canvas; the frame's wood is shared, and a see-through one would lose its
shape). pack build writes this canvas under that texture's name, so only
that painting changes; if nothing qualifies, nothing does. With
GUAR_CANVAS=1 in the environment, pack build says where it is.

The picture comes from the maintainer and isn't under the GPL. It's toned
down a little (darker, less saturated, warmer, darker at the edges) to sit
among the game's paintings, and stored as a DXT1 DDS (128x128, mipmaps), so
it goes through the converter like any texture.
"""

from __future__ import annotations

import base64
import zlib

from pack import normalize

KEYWORDS = (("painting", "portrait"), ("tapestry",), ("banner",))
CANVAS_WORDS = ("paint", "portrait", "canvas")

_DDS = (
    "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"
    "ACuJq8yLIjnqvjcvbpzIasmCwIDMi4Q59yr+dq+kJkr9qostjqQqc/2Cq+BOnGt7/X6iqU6ci4OvrYsKTpwNlFXt"
    "rb8tlO2LAID+/g2U7Yuggv/+7YvMg/j4+PrMi4t7iqro4IuDSnMLAgIKi4NkOVhw4IDlUQIx16oKKuRRQzkLCqhe"
    "JWJDOYDq/1WDSaEg4Pr6XsIoQRDweH/fY0FBGFVVlS1HWqEoffu+L+lqQzHta2LgyWJEKRWVNS0RtcyDAgMLCfCs"
    "7Iv4eOCAbpxqe3pfvghupCp7tavo+q+sq4O+eqk1LZzoaqjWqKgNlOhyAqn6+g2UCXPg//9XKXMjOVxQ0P7siwZa"
    "CSuqvU6ci4OC61/Vr6RKe//X/QqPpMyLVSojD4+krIOLnmCoTpyLg7eogqpOnA2Uoqn3Xi6U7IuAqHjqDZTMi67o"
    "q7Xti8yL+vqu+syLi3uo6ur6rINre6Cqq4qsg0pzLysvvcyLi4OCAKK9q4NjOVZccICEQeIo+v//XAIxwiCA+vj6"
    "wihhGOj4Xv6kQWEYVdW1DUZaoSCtqyoCi4PFSbUvKwpKe0Qx+OB4+OZBRCmY15V68KwHSgsJCS3wrK+kQKAqiNCs"
    "7JPqaFj6DJSLg7T6/DxupKuLJYnz2gyUKXvogOBay4spe35gAhXsk2diX1+6IKuLxUnVv6oA7ItnWrWrAABunIuD"
    "PSsrC6+kbpwY0KCyr6QNlJZYaL6PpC2U+PLt9U6c7YtYwqqoDZTMi4DdfqgNlMyLqv968syLjIMAoKp+zIusg4Cq"
    "63+sg4t7sKCgrqyDi4OCqqqqzItKc/3/+wusg0p7L73VXg2Ua3vCqv9Vq4PiKF7ggADJYsEgVVf+/KQ5YRjXLwCA"
    "BkpDMSkqCgsqc0dStb09LQ2UKnOtqQsKCmtkMfj8fFwGSkQper+VNdCkBkoJCwsC8KyvpPD8sPDQrAyUeHh4fi2c"
    "q4unvzuOLZyri1xW393skyl7XFRW10qD6HL/f3roq4vocgKtrb3Li2qDKr+9rS2Mq4O/rysrb5wNjK0vL6+PpA2M"
    "oHp6/4+kLZTf/Y0Kj6QtlNfa+mJOnMyLuHpq6i2UzIvg4OLhDZTti8CBiSftk6yDX37++KyLi4Pq4MLCjINre//6"
    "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"
)


def dds() -> bytes:
    """The canvas, as a DDS file."""
    return base64.b64decode(_DDS)


def pick(
    model_textures: dict[str, list[str]],
    placements: dict[str, list[tuple[str, bool]]],
    see_through: set[str] = frozenset(),
) -> tuple[str, str, str] | None:
    """The texture to replace, its model, and the cell it's in; None if no
    model qualifies. model_textures: each model's textures (pack names);
    placements: each model's placed objects, as (cell, ordinary interior);
    see_through: textures with transparent texels."""
    users: dict[str, set[str]] = {}
    for model, textures in model_textures.items():
        for t in textures:
            users.setdefault(normalize(t), set()).add(normalize(model))
    best = None
    for model, textures in model_textures.items():
        m = normalize(model)
        base = m.rsplit("/", 1)[-1]
        tier = next((i for i, words in enumerate(KEYWORDS) if any(w in base for w in words)), None)
        placed = placements.get(m, [])
        if tier is None or len(placed) != 1 or not placed[0][1]:
            continue  # one copy, in an ordinary building
        own = sorted(
            (
                normalize(t)
                for t in textures
                if users[normalize(t)] == {m} and normalize(t) not in see_through
            ),
            key=lambda t: (not any(w in t for w in CANVAS_WORDS), t),
        )
        if not own:
            continue
        key = (tier, len(textures) == 1, zlib.crc32(m.encode()))
        if best is None or key < best[0]:
            best = (key, own[0], m, placed[0][0])
    return best[1:] if best else None

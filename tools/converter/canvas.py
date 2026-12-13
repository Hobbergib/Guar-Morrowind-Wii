"""A canvas of Guar's own for one painting in the game, chosen by pack build.

pick() chooses the painting: a model named for a painting or portrait (else
a tapestry, else a banner) placed once in the whole game, inside an
ordinary building (not an interior that behaves like an exterior, as
Mournhold's squares do), with an opaque texture no other model uses (its
canvas; the frame's wood is shared, and a see-through one would lose its
shape). pack build writes this canvas under that texture's name, so only
that painting changes; if nothing qualifies, nothing does. With
GUAR_CANVAS=1 in the environment, pack build says where it is.

The picture comes from the maintainer and isn't under the GPL. It's stored
as a DXT1 DDS (128x128, mipmaps), so it goes through the converter like
any texture.
"""

from __future__ import annotations

import base64
import zlib

from pack import normalize

KEYWORDS = (("painting", "portrait"), ("tapestry",), ("banner",))
CANVAS_WORDS = ("paint", "portrait", "canvas")

_DDS = (
    "RERTIHwAAAAHEAoAgAAAAIAAAAAAIAAAAAAAAAgAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAACAAAAAEAAAARFhUMQAAAAAAAAAAAAAAAAAAAAAAAAAACBBAAAAAAAAAAAAAAAAAAAAAAADthEdT"
    "Ly0tL/StMJUpCQktVr7UrXtiwoLUtbOttSUnKBfGtLUtLbXVN872vXpo/v/WvTGleHh4eHClDJ0Aqv5Xb62sjGBq"
    "el9tjGprCr7+XtGc7HsKq6310Zzte+DirvWwlA6E1asCAJGlr4zLj6/V7ISlW15+fHirY2ZbCy+trfCMqmM1JS0t"
    "1J1RlQmrr62TnS1seHj46E50i2N/evh4a2vJWvp46Coqa6la1bWvAIxzCmP1vasKzXsra/2/qgrNe0trf/6qqIx7"
    "K2t1/qqoS3Pqanr4oAALc4lifnr44OpyiWJVtS8K6nJpan36+KCpcmlq/aouL8lyiWr96uDgzYQJbDW3v682vg+N"
    "vb09LbnWNrb9iwICmM70tVd6YGDUtXGlAKj+VfW9UJ0Aqv/11LUwpXh+6oJwpQydV1ZcWCydi4R4ePjgzIyKa15+"
    "/ugLdGpj/1de6O17Slsq/9//b4zMawCr/f3ujAx8KiuttS2Vx2N4eGDqymNHWy0tPT+RnetrLSsLC7OdUZUvKwJg"
    "cpUNdOjgeF4tdItjeHr6+gx0a2NV/b8LToRLa1X9qwJOjGtz1f+qAG6ErHO9ryoIToSsc9566OAOhIxzV/+/K82D"
    "S3tX/74IzIMKa1/++ugLc8lqq6q43OpyiWrAwOD6ynKJaq2tr6+pcolqqCoqCg2Va3xVVf/4d8bNjC0ttfW5zhS2"
    "Agqq7ZjOEJXo+Hp+UZ2LhKj6fv6xpauECi+9tRS2j52Cgqu10aUrlXh4eOBMnSuN6v9Vl4+dzIRf/6sCb6UrbFf+"
    "qADNpOtrVf/6oEuc7HNV1/4AjKQJdPfX1yALnQhkenr6oA2NqFvVtb8q0aXtjC0pK6qypU18oODoeo+E7Gv8/ve3"
    "joSra19f+qAPletr/a2tK7KtjYT9rysK07WvlFX/6qBxpY2M1f/++O+U7Xt66uCgTozMe61v6oCQnKx7/f2rAy6M"
    "a3N6evqgrHvJaldX+uDJaolioKD4fqlqiWIAAC+1qXKpaiqv1VVOlcuEWHh4ei+ViXQrr/9V062rfAKrrbWTpRGV"
    "eOqCAnKdrYR/euiADpVqfK+//niwnaqEKqu9/RG20J176aspccVNjdf/CgB37k+1VVX/Cxr3UMVV1b+AOvcxxVWr"
    "AAIa9zDNVaoCABr3cNVV+qAI+f7svF/6qoAT9sysVf+qAE7Vj6VVfugALb2ufF9e+qBwnW18Vb0tCvOtz4xV/4oC"
    "sq3ujNX++uA0vnCdLS0tLVXGsq1eeHBg0q0OlV5+6OiSra6MX/evD7K1Tox//uqoEKVvlOnr6nhvlO2DYOD4Xs2D"
    "Cmt4eHj4CmuJYldVX+jqaoliVVVVr8pqqWKr/X+qbZWJfPp+euiJfCdsqF5aeJKdKGytLS0tNr5xna2rCwo2vpKl"
    "X3poaDCVSnx4ePjoy6yqfP39ryuR7eyk7bUty9j25pqrCgr1nP+Uzb3/4IN895jegCsJi5z39s0LLphwfP943rrq"
    "5pic/1feuLBjSVv/Fd6ouHBj+f707fbc3lrX/tLlX+qio/H1zLxe+KAA0f0urVX//qhwzTS+X1deeHXGsaV64qCg"
    "NL6QpS2/vrhUxtKt4OpqehO2kaVfqwsLNcZwpfWvKgoUxnKtf+rooBbWj5xfX78KNtYOjLUD8PoyrYx7VvyqoNGk"
    "bHNV/6oA8aRsc1X/qgDxpGx7Vf+qANCd6oR+eKCALYVIbF9ffuCznUpsLS0tLRW206ULCQuLFbYPneBweF4yzY2c"
    "X1//L3fuS6S1LQIAO/doq2pqgAAO5YSSrQkJDzr/67stl19/O/esowAAK9W9/1feSuiqrXv/Nt6y8enre/823sbm"
    "q6s6//XdQWnLq/n+ct1ye3qgl/Yx1ePBweN1/kzMrq7cXHT+L+W6I7udlPaMzL7eXFjtzJTGVVVeeFS+saX6emhg"
    "E7ZPnaD631dVxpClra0tLZfeFL79qauCNtZTxfq4rG033lLFq6cJAxbW8qxa+LiuFcYyrVW/KgAVxlOtVfuiANO9"
    "jpTq4OCY9cUxpV37ogDSnQyFoOB6fk6Ni3R4+F5fkp2sfA0NLa3TtZKdKr+1PSrE87W9LaurVO5MtK0DAq/Y7lPF"
    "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"
    "ACupqxG1IknqvzcP9cWsg8mCwIAyrcVJ9yr/dnjWqWL9qostWNZPlP2Cq+D2zfKs9X6ACVjWE7WvrYsKeN72zf2L"
    "Dyp43hfWg4JV13jeN9aKAv//eNY3znr6uv5Y1hbOL67qchbO1b2tg4KL9cVmYlhw4IDGemFR16ACCsWCwlkLCqpe"
    "JpOjUYDq/1XkaYAo4Pr6fsEwIBDweH7/w1kgGFVVlS0Jc8Awffu+L82DhDnta2LgrnNlMRWVNS363vOcAgMDCdne"
    "MrX4eOCg1cVvnHpfvggW1i6Utavo+lbW0ay+eqk1tMXMi6hXqKhzveyTAqn6/3O9zJPg//9fT5xDQV5Q0P4ytahy"
    "CSuqvdXFsKSC6//VmNZPnP/X/QtY1jOtVSojC5nedLXJl3CqN9YztbWoAypY3vbNgqmvXlje9s2iuHr6N9bWzaog"
    "Ai031hfW4u4PwBfO9sXwWHByN9bWxaItLQtX1rS9LS0ttXjWFs5qoPpV9c3kUVZceIAlYiFB+v//XEJJ4TCA/n56"
    "4TBgIOBYVlZkWkAYVdW1DUlzoDDtqyoCEq1mWrWvKwqQnKUx+OB4+GlShTHY15V6utaqUgsJCS3a3lfOYKiqqnjW"
    "U7XqYFj4U72wpLT7/Dz11fGsJY37WnK9LZzogPBaz7QMnH5gAjUxvQl7X1+qANCsRmLVv6oAEa3pcrUqAAAXxrCk"
    "PSsrC5nWFsYa0KCymd7WxZZYar541vbFuOKJJVjW1sVcSqqoF861vYC97ig41vbNv1V/8vbNtcUIAKpeN9bWzYqr"
    "/X0WztbF+riot1fWF86Jra21l96Uvf1/6gIWzpS9L7XVXJjelL3Aov9V1cUiOV7ggAAOhOEwVVf++GdSgChVvwCg"
    "6WLDSa0qCguwpCpz9b29LdXFcJytqQsCT4zFOfj8fFyJUoUxWr+XNZnWqloJCwsC2t54zlpe2vB41lO9cHB4eJPF"
    "8aynvzuOk8XwtFxW190xvS2cVFRW106ky5P/f3ro0KzLkwKtrb3xrK+kLrW1LbW1Ea3VvS8vOMaVtT0tL6uZ1rW9"
    "4np6/7ne9sXf/Y0Kud72xbb64sBY1rW9uHpqqlfW1cXioKLBeN72zaqJDS831rXFXuqooDfW1s19empr1s21xS+q"
    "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"
    "SEr/CbXXznuqWiU813XOe+piD66Lje97iVIq2l//cIyJUrhaff/SnCxrYmP19ZGUbHN/Kzf+sZRsa6XWeHpQjExr"
    "Du9v77W9rXsLLZW1N84TrQv64on2xRKtVft/KPbNMrXtiguq9s3RpNe3johX1lO99S8vezfWU7W/Pi6JV9Yzrfh+"
    "X//VxdGkqwkLAlfWMrX31r4v9c0StatY8hgWzhK1qoPCaNXFsZx+qjojNs6Me/3qiAi1xepqeuqqqJS1iFpV/6oL"
    "sZxISl9e/qitc2lS1//u4gtjB0K7CNb8bGsoSv5Wv6ILYwdC3qonp41zylpfLyfNzntISvV3+IJMa0hKpQmi641z"
    "qlrt62J7znuqWv93Lw1wlAtj1d9qi41zaVILrz0vUIwLY2Li+kJwlKpaqquvLVCMzntri7Wo9cUPhP39tS131pGU"
    "9a8qCJjeU63t66r4N9ZTrTovr632zVS1LuRe1DfOVLWq+9cnFs4TrYLo4FgWzvKsoqqr3zfOM63niSqPmN4ztfrg"
    "ev031pCceF+qoDbO0aQ1C+DqFtYPjKiqa+q53lCc7+/9LtnmsKSu9d/49c2QnNbvi/rVxZCc6fquDlfWkJxf64Iq"
    "Fs6pWt9e6oJztUtrV1V9oJCcC2tVVVcA7oNISq8/f+oPhChKCr61pc57C2Pvtnjo73tISnrqKrAQhIlS9bXqgu97"
    "aErfoCBfD4SFMSoKqq3Oe4dKiqh6f+97qVKDKr+VcIxMa9V/Lqq0vY1z1TUvP3fWEqWpAgCid9aUvaoKempX1vKs"
    "qAAiXvStyGMtLS0vuc7TrV9f+sAWxpKtAgv/VbW1DZ34WF56jq2Ka/h6fvrQnIprgqtVVTCdzHMLKr/9DY1nW9fW"
    "3NyznetrDQkLA1KVrGtceHheDXzJWlf/qwouhApj/b8rAC6ES3NXf/6ojHuJYn76qIDqcoli7YOAiKlyiWqvi6Eq"
    "FLarfDW111d4xs2EgOD7vXGda4Q+nt54M7YLjWDqr6XU3QyNVdX/Khr/S4RVX68K2fYKhFVVqgCW/uhrV9f6oI/F"
    "73zre3rgsqXLa1/9rwoTtix0tS0vKjS+roxXevjocKXte19+qgLQnIx7f/rg8Mx7qWJ3XlxcyXKJYiqttf3QnUds"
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

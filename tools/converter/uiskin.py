"""The interface's window pieces: ui/<piece>.gtx in the pack.

OpenMW draws Morrowind's windows with the game's own textures (MyGUI skins
in files/data/mygui: openmw_windows.skin.xml's MW_Window with the thick
border and the caption's head blocks, openmw_box.skin.xml's MW_Box with the
thin border, openmw_button.skin.xml's MW_Button with the button frame).
They're in every copy of the game (Morrowind.bsa, textures\\menu_*.dds), so
the converter takes them from the player's files, as it does every texture.

Each becomes an RGB5A3 .gtx of its own size (all powers of two, so the
Wii's GX can repeat an edge along a window's side, as MyGUI's TileRect
does), one level: about 60 KB together, loaded once (ui/uiskin.c).

The journal is drawn on the game's own open book (openmw_journal.layout:
textures\\tx_menubook*.dds), with the words written on it as buttons, as
they are and with the pointer over them (ui/bookskin.c).
"""

from __future__ import annotations

import texture

# The pieces, by the game's names (textures\\menu_<name>.dds). The engine
# (ui/uiskin.c) knows the same list.
FRAMES = ("thick_border", "thin_border", "button_frame")
CORNERS = ("top_left_corner", "top_right_corner", "bottom_left_corner", "bottom_right_corner")
EDGES = ("top", "bottom", "left", "right")
HEAD_BLOCK = (
    "head_block_middle",
    "head_block_top",
    "head_block_bottom",
    "head_block_left",
    "head_block_right",
    "head_block_top_left_corner",
    "head_block_top_right_corner",
    "head_block_bottom_left_corner",
    "head_block_bottom_right_corner",
)
OTHER = ("divider",)


# The book's: pictures, stored as any texture is (some 100 KB), and the words.
BOOK_PICTURES = {"book": "tx_menubook", "bookmark": "tx_menubook_bookmark"}
BOOK_WORDS = (
    "options",
    "prev",
    "next",
    "close",
    "journal",
    "topics",
    "quests",
    "cancel",
    "quests_all",
    "quests_active",
)
WORD_STATES = ("idle", "over")


def book_words() -> list[str]:
    return [f"book_{word}_{state}" for word in BOOK_WORDS for state in WORD_STATES]


def piece_names() -> list[str]:
    names = [f"{f}_{e}" for f in FRAMES for e in EDGES + CORNERS]
    return names + list(HEAD_BLOCK) + list(OTHER)


def source_name(piece: str) -> str:
    if piece in BOOK_PICTURES:
        return f"textures\\{BOOK_PICTURES[piece]}.dds"
    if piece.startswith("book_"):
        return f"textures\\tx_menu{piece}.dds"
    return f"textures\\menu_{piece}.dds"


def pack_name(piece: str) -> str:
    return f"ui/{piece}.gtx"


def convert(data: bytes, name: str) -> bytes:
    """A menu texture's DDS as an RGB5A3 .gtx, full size, one level."""
    image = texture.read_dds(data, name)
    rgba = texture.level_rgba(image, 0)
    tex = texture.GxTexture(
        image.width,
        image.height,
        texture.GX_TF_RGB5A3,
        1,
        True,
        texture.rgba_level_to_16bit(rgba, image.width, image.height, texture.GX_TF_RGB5A3),
    )
    return texture.write_gtx(tex)


def convert_picture(data: bytes, name: str) -> bytes:
    """The book or its bookmark, stored as the world's textures are, one level."""
    image = texture.read_dds(data, name)
    del image.levels[1:]
    return texture.write_gtx(texture.convert(image)[0])


def build(names: set[str], read) -> tuple[list[tuple[str, bytes]], list[str]]:
    """The pieces found among the VFS's names, converted: (pack name, gtx),
    and the names of those missing or unreadable."""
    out, missing = [], []
    for piece in [*piece_names(), *BOOK_PICTURES, *book_words()]:
        source = source_name(piece)
        if source not in names:
            missing.append(source)
            continue
        try:
            make = convert_picture if piece in BOOK_PICTURES else convert
            out.append((pack_name(piece), make(read(source), source)))
        except texture.TextureError as e:
            missing.append(f"{source} ({e})")
    return out, missing

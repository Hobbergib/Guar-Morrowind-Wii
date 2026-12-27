"""Makes a small made-up game for the automated runs (tools/autotest.py):
no Morrowind files needed. Writes a "Data Files" folder (Morrowind.esm,
meshes, textures) that guarconv pack build turns into a pack.

Outside, Seyda Neen's cell (-2, -9), flat land, with two doors near where
coe puts you (the middle of the cell, -12288 -69632): north, one into "Test
Room"; and, once back out, east of where its way out leads, one into "Dense
Room". High up east of where coe puts you, an animated banner and a
sliding box, and the same two in -1, -9 (tests/game/anim.txt). In Test
Room, you stand at 0 0 0 facing north with doors all round, about 150
away: north, the way out (to -12288 -69932, facing south); east, a locked
one; west, one to "Test" (the pack only has "Test Room"); south, one
to an exterior the pack doesn't have; north-east, a slab that swings open;
north-west, one whose model has no collision. Dense Room's floor is 8,192
collision triangles, with a basement floor 600 below it (placed first, so
it's gathered first); its door puts you at 100 100 0, on the floor, and
its Border Door, south of there, out to the west edge of -1, -9, below
the land and facing west, across the border.
Step Room (coc only; you start at 0 0 0 facing north) has, 150 from the
middle: north, a step 30 high (OpenMW steps up 34); east, one 50 high;
south, a ramp of 30 degrees (walkable up to 46); west, one of 60.
High up to the north (tests/game/shots/skinned.txt, tests/game/anim.txt):
a skinned banner bent by its bones at rest, and either side of it two
models that animate by themselves (AutoPlay): on the left a banner whose
lower bone swings it from side to side, on the right a box sliding to and
fro.

Creature Room (coc only; tests/game/creatures.txt) has two creatures 700
ahead, banners as creatures (two bones, Bip01 at the top), playing their
idle (actors.py, animset.py): on the left test_beast, whose
record names r/test_beast.nif (a red box) but which is drawn with
r/xtest_beast.nif because r/xtest_beast.kf exists (OpenMW's
correctActorModelPath), its record's scale 1.5. Its .kf has a Walk group
(the lower bone straight, Bip01 300 to the side) and an Idle from 2 to 4.5
that loops from 2.5 to 4: the lower bone swings 60 degrees one way and the
other, and Bip01 slides 40 sideways (reset: the movement root's sideways
translation isn't drawn) and rises 20 (kept). On the right test_biped,
bipedal with no .kf of its own: its idle is meshes/xbase_anim.kf's, the
lower bone swinging over 2 seconds. Both stand on their origin, 160 tall,
and are placed high up: as OpenMW's World::adjustPosition does when they
come within range, test_beast is traced down onto the floor (its box is
its record's own model's collision box, the red box's: the x model has
none), and test_biped, whose model has no collision ("NC"), only goes 20
up. Farther back: test_flier (flags: flies), test_beast's model, 20 up
from 200 and no lower; test_beast_dead (no health), lying in its Death1's
last pose (the upper half folded over), traced down onto the floor.

The player is a man of "Test Race", 1.1 tall, and the first-person
skeleton (xbase_anim.1st.nif, posed by xbase_anim.1st.kf's idle) has its
neck 110 up at the start of idle and the head 5 forward and 12 above that:
OpenMW's eye is then 5.5 forward and 134.2 up, the neck 121 up.

Pile Room (coc only; you start at 0 0 0 on its floor; tests/game/pile.txt)
has 100 sheets under the floor, 20 apart from 300 below it: 200 triangles
straight under you, gathered before the floor's. Ahead, test_beast
and test_beast_dead are placed at scales a mod could give them: 0 and -1.

Exterior 4, -9 stands on its own (tests/game/ridge.txt): coe puts you on
the corner of a square of land whose corners are 0, 48, 0 and 48 high,
facing the low corner opposite. As drawn, and as OpenMW's bodies walk it, a
valley runs straight there; split the other way, as Bullet's rays read
land, a ridge 48 high crosses it. A door stands in the valley, past the
ridge that isn't drawn.

Scripts (tests/game/scripts.txt runs them with the console's "script"):
TestScript counts TestCount up, halves TestFloat, doubles TestLong and
shows a message; EnableScript sets TestCount to 100, then stops at Enable
(the console's runs have no object to enable), before setting it to 200.
TestShortWrap starts at 40000, which a short holds as -25536 (OpenMW's
floatCast).

Scripts that run by themselves (tests/game/localscripts.txt): "Main" and
the start scripts FrameCounter (counts frames in TestFrames, and keeps the
player's x in TestPlayerX) and NoTarget (counts once, then stops: it asks
for an object it doesn't have). In Test Room, test_box (400 above where you
start) runs BoxScript every frame: counts its runs and the CellChanged it
sees, keeps its distance to the player, its height and its turn (0.5
radians), the player's heading and test_target's (0.25) and where it was
placed, and the first time
disables test_target (a static, high up to the north-east) and starts HelperScript on
itself, which counts five runs, disables the box and stops. test_bad's
BadScript counts once and stops for good at Random -1, and test_missing's
MissingScript at GetHealth, which Guar doesn't have yet. test_mover's
MoverScript moves (SetPos, Move), turns (SetAngle, Rotate) and scales
itself, goes back (SetAtStart) and then to Step Room (PositionCell); the
Player* scripts move the player (tests/game/moves.txt).

The game's font is Fonts/test_font.fnt and .tex, named by a Morrowind.ini
beside Data Files: debugfont.c's 8 x 8 glyphs at twice the size, each cut
to the columns it uses, a texel of kerning each side, lines 20 tall. The
same .ini sets [FontColor]'s color_normal_pressed to 250, 240, 230
(tests/game/menufont.txt).

The loading screen's one splash picture (tests/game/loadscreen.txt) is
Splash/Splash_Test.tga, 64 x 64: red at the top left, green at the top
right, blue at the bottom left, white at the bottom right.

NPC Room (coc only; tests/game/npcs.txt) has test_npc 400 ahead, facing
you, placed 300 up: dressed as OpenMW dresses NPCs (npcs.py, attach.py) on
meshes/xbase_anim.nif's skeleton, with its race's skin for the chest (an
upright banner skinned to Bip01 and Bone Low, swung by xbase_anim.kf's
idle) and its record's head (a box on the Head node, 160 up). Test Race is
1.1 tall and 0.9 wide for a man (the player's first-person body only takes
the height: Npc::adjustScale). Its box is the skeleton's Bounding Box, 60
wide, whatever the race's shape.
test_npc_dead, to the right, has no health: it lies in xbase_anim.kf's
Death1's last pose, its upper half folded over.

Walk Room (coc only; tests/game/wander.txt) has a path grid of three parts:
on the right three points in a row, 300 300, 800 300 and 800 800; on the
left two, -800 300 and -800 800; behind, -300 -500 and 300 -500. On the
first stands test_walker, a creature that wanders 3000 round (AI_W) and never
idles: it walks the row, 150 units a second. It's 80 wide and 20 deep, so its
collision box turns with it. On the left test_npc_walker, an NPC, does the
same between its two points and never comes over to the right, near as that
is; and so does test_skeleton behind, a creature whose record says only that
it's on two legs. test_npc_stander, straight ahead, wanders 0 and always
picks idle2, a bow. Those on two legs walk by xbase_anim.kf's WalkForward,
which goes 100 units a second.

Pool Room (coc only; tests/game/swim.txt) is under water up to 800, over
test_floor. test_fish only swims: placed 300 up, it wanders 600 round, 120
units a second by test_walker's walk (it has no swim of its own). test_bird
flies, 2000 up, which is far enough over the water for OpenMW's fliers to
wander, and as fast. test_npc_diver, on the floor, wanders too, but no NPC
picks a place in water to go to: she hangs where she is, 20 higher each time
the room loads, as OpenMW's do. test_beast_dead, 100 up, floats there in its
SwimDeath's last pose, its upper half folded the other way.

Errand Room (coc only; tests/game/errands.txt) has people with somewhere to
go. On the left test_npc_traveller goes between -800 800 and -800 -800 (AI_T,
twice, repeating), past -800 0. On the right a wall runs along y 0 from 300
on, with a gap from 645 to 755 and door_errand in it, whose hinge is on the
left and which opens to the south; test_npc_doorman, south of it at 700 -600,
goes to 700 600 and back, so the first time it opens on him. In the middle
test_npc_follower (at 0 250) and test_npc_second (at 150 400) follow the
player (AI_F), and test_npc_guide (at -300 -500) leads them to -300 800, once
(AI_E), along the path grid's points at x -300. NPCs walk 140 units a second
and run 259. test_npc_orderly, at 450 300, does what her script says, a step
at a time (ORDERLY_SCRIPT; tests/game/orders.txt).

Company Room (coc only; tests/game/company.txt) has test_npc_friend, 350
north of where you start, who follows the player, and test_npc_pal, at 200
450, who follows test_npc_friend; test_npc_late, 900 south, follows the
player too. Friend's script counts its runs in TestFriendRuns. The door 150
north leads to exterior 20, 20 (the middle of it), the first of a row of
five with land, up to 24, 20, far from everything else; the door there leads
back. There, 300 from the border to the next cell, test_npc_shy follows the
player but not through doors that lead inside (her script's stayoutside).

Hello Room (coc only; tests/game/hello.txt) has people with a Hello setting
of 30, who greet from 180 units: test_npc_host, 500 north of where you start
with his back to you, who stands there, and test_npc_passer, who goes between
-800 -600 and 800 -600. The voice topic Hello has one line, for those of the
class Talker, as they are; test_npc_mute, at -700 500, isn't.

Talk Room (coc only; tests/game/talk.txt) has four to talk to, 150 from where
you start, facing you (TALKS): north test_npc_sera, "Old Sera", who greets a
stranger otherwise than someone she knows and has a secret, a long story and
more; east test_npc_gruff, "Gruff Nob", who only talks about it to those he
likes; west test_npc_joe, "Silent Joe", who has no greeting; south
test_parrot, a creature with a few words of its own.

Square (coc only; tests/game/talk.txt) is an interior that behaves like an
exterior, as Mournhold's squares do: another test_parrot, 150 north of where
you start, speaks of the weather there.

Shop Room (coc only; tests/game/items.txt): test_npc_trader, "Bett", 150
north, sells a ring for 30 gold and gives alms; you have 10 gold and a shirt,
as the player's record says. Her script counts your rings in TestRings, and
gives her two tokens (which have a script, so they never stack) once you have
one. test_npc_twin stands at -400 400 and 400 400, with 2 gold and one thing
from a random list; test_chest, 150 south, has 25 gold and three such things.

Usage: python3 tests/game/make_world.py OUT_DIR
"""

import math
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "converter"))
sys.path.insert(0, str(ROOT / "tools" / "converter" / "tests"))

import uiskin  # noqa: E402
from actorstats import TRAVEL, WALKS, Package, Stats  # noqa: E402
from cells import CellFile, Placed, write_gcl  # noqa: E402
from esm import Header, Record, write_content_file, zstring  # noqa: E402
from test_actorstats import grid as path_grid  # noqa: E402
from test_cells import interior_with_light, placed  # noqa: E402
from test_collision import string_extra  # noqa: E402
from test_firstperson import IDLE_KEYS, key_map, keyframe_data, kf_nif, skeleton_nif  # noqa: E402
from test_font import make_fnt, make_tex  # noqa: E402
from test_loadorder import exterior, named, sub  # noqa: E402
from test_nif import (  # noqa: E402
    boolean,
    f32,
    i32,
    links,
    material_property,
    nif,
    node,
    object_net,
    shape,
    source_texture,
    texturing_property,
    tri_shape_data,
    u16,
    u32,
)
from test_npcs import levelled  # noqa: E402
from test_scripts import script  # noqa: E402
from test_splash import tga  # noqa: E402
from test_terrain import land, ltex  # noqa: E402
from test_texture import dds, dxt1_block  # noqa: E402

X0, Y0 = -12288.0, -69632.0  # the middle of exterior -2, -9
ROW_X, ROW_Y = 20.5 * 8192.0, 20.5 * 8192.0  # and of 20, 20
IDENTITY = (1, 0, 0, 0, 1, 0, 0, 0, 1)


def textured(name, vertices, triangles, extra_text=None, texture="tx_test.tga"):
    """A model of one textured shape; extra_text: a string on its root
    ("NC": no collision). Its texture coordinates are all one point, so it
    shows as one color (its texture's), which tells things apart in
    screenshots."""
    records = []
    if extra_text is None:
        records.append(("NiNode", node(name, children=[1])))
    else:
        root = object_net(name, extra=5) + u16(0x0C) + f32(0, 0, 0) + f32(*IDENTITY)
        root += f32(1) + f32(0, 0, 0) + links() + boolean(False) + links(1) + links()
        records.append(("NiNode", root))
    records += [
        ("NiTriShape", shape("Tri " + name, 2, properties=[3, 4])),
        ("NiTriShapeData", tri_shape_data(vertices, triangles)),
        ("NiTexturingProperty", texturing_property(6 if extra_text else 5)),
        ("NiMaterialProperty", material_property()),
    ]
    if extra_text is not None:
        records.append(("NiStringExtraData", string_extra(extra_text)))
    records.append(("NiSourceTexture", source_texture(texture)))
    return nif(records)


AUTOPLAY = 0x2C  # a node's flags with NiBSAnimationNode's AutoPlay (0x20)


def keyframe_controller(data, start=0.0, stop=2.0):
    """An active NiKeyframeController, cycling over start..stop."""
    return i32(-1) + u16(0x08) + f32(1.0, 0.0, start, stop) + i32(-1) + i32(data)


def y_turn(degrees):
    """A quaternion (w, x, y, z): a turn about y."""
    half = math.radians(degrees) / 2
    return (math.cos(half), 0.0, math.sin(half), 0.0)


def skinned_banner(
    name, texture, animated=False, top_bone="Bone Top", upright=False, facing_north=False
):
    """A banner skinned to two bones, as the game's animated ones are: 80
    wide, hanging 160 down from its top bone; the lower bone, at the
    middle, stands turned 60 degrees about y in the file (its rest pose)
    though the skin is bound straight, so drawn right the lower half swings
    sideways in the banner's own plane, a bent flag seen from the front
    (scene/skinpose.c). No collision ("NC").

    animated: the root is an NiBSAnimationNode with AutoPlay and the lower
    bone's keyframe controller swings it from 60 degrees one side to 60 the
    other and back, every two seconds (scene/animkeys.c): a flag in the
    wind. top_bone: the top bone's name (a creature's: Bip01). upright: it
    stands 160 up from that bone instead, as a creature stands on its
    origin (the lower bone is then the upper one). facing_north: its front
    faces +y (an actor's front, seen from ahead of it), not -y."""
    up = -1.0 if upright else 1.0
    xs, zs = (-40.0, 0.0, 40.0), tuple(up * z for z in (0.0, -40.0, -80.0, -120.0, -160.0))
    vertices = [(x, 0.0, z) for z in zs for x in xs]
    triangles = []
    for row in range(4):
        for col in range(2):
            a = row * 3 + col
            b, c, d = a + 1, a + 4, a + 3
            triangles += [(a, d, c), (a, c, b)]
    if upright != facing_north:  # mirrored (upright) or turned: wound the other way
        triangles = [(a, c, b) for a, b, c in triangles]
    top = [(v, 1.0) for v in range(6)] + [(v, 0.5) for v in range(6, 9)]
    low = [(v, 0.5) for v in range(6, 9)] + [(v, 1.0) for v in range(9, 15)]

    def bone_node(node_name, children, translation, rotation=IDENTITY):
        out = object_net(node_name) + u16(0x0C) + f32(*translation) + f32(*rotation) + f32(1.0)
        return out + f32(0, 0, 0) + links() + boolean(False) + links(*children) + links()

    def skin_bone(weights, translation):
        out = f32(*IDENTITY) + f32(*translation) + f32(1.0) + f32(0, 0, 0, 200)
        return out + u16(len(weights)) + b"".join(u16(v) + f32(w) for v, w in weights)

    c, s = math.cos(math.radians(60)), math.sin(math.radians(60))
    turned = (c, 0.0, s, 0.0, 1.0, 0.0, -s, 0.0, c)
    skin_data = f32(*IDENTITY) + f32(0, 0, 0) + f32(1.0) + u32(2) + i32(-1)
    skin_data += skin_bone(top, (0, 0, 0)) + skin_bone(low, (0, 0, 80 * up))
    root = object_net(name, extra=10) + u16(AUTOPLAY if animated else 0x0C)
    root += f32(0, 0, 0) + f32(*IDENTITY) + f32(1)
    root += f32(0, 0, 0) + links() + boolean(False) + links(1, 3) + links()
    low = bone_node("Bone Low", [], (0, 0, -80 * up), turned)
    if animated:  # its controller: record 11
        low = object_net("Bone Low", controller=11) + low[len(object_net("Bone Low")) :]
    swing = [(t,) + y_turn(a) for t, a in ((0.0, 60.0), (1.0, -60.0), (2.0, 60.0))]
    animation = [
        ("NiKeyframeController", keyframe_controller(12)),
        ("NiKeyframeData", key_map(1, swing) + u32(0) + u32(0)),
    ]
    return nif(
        [
            ("NiBSAnimationNode" if animated else "NiNode", root),
            ("NiNode", bone_node(top_bone, [2], (0, 0, 0))),
            ("NiNode", low),
            ("NiTriShape", shape("Tri " + name, 4, properties=[7, 8], skin=5)),
            ("NiTriShapeData", tri_shape_data(vertices, triangles)),
            ("NiSkinInstance", i32(6) + i32(0) + links(1, 2)),
            ("NiSkinData", skin_data),
            ("NiTexturingProperty", texturing_property(9)),
            ("NiMaterialProperty", material_property()),
            ("NiSourceTexture", source_texture(texture)),
            ("NiStringExtraData", string_extra("NC")),
        ]
        + (animation if animated else [])
    )


def sliding_box(name, texture):
    """A rigid box 40 across under a node an AutoPlay NiBSAnimationNode's
    keyframe controller slides 100 along x and back every two seconds: a
    part moved by an animation without a skin (mesh.py binds it to its node
    as one bone). No collision ("NC")."""
    v = [(x, y, z) for z in (-20, 20) for y in (-20, 20) for x in (-20, 20)]
    faces = [(0, 2, 3, 1), (4, 5, 7, 6), (0, 1, 5, 4), (2, 6, 7, 3), (0, 4, 6, 2), (1, 3, 7, 5)]
    tris = [t for a, b, c, d in faces for t in ((a, b, c), (a, c, d))]
    root = object_net(name, extra=6) + u16(AUTOPLAY) + f32(0, 0, 0) + f32(*IDENTITY) + f32(1)
    root += f32(0, 0, 0) + links() + boolean(False) + links(1) + links()
    slide = object_net("Slide", controller=7) + u16(0x0C) + f32(0, 0, 0) + f32(*IDENTITY)
    slide += f32(1) + f32(0, 0, 0) + links() + boolean(False) + links(2) + links()
    keys = [(0.0, -50.0, 0.0, 0.0), (1.0, 50.0, 0.0, 0.0), (2.0, -50.0, 0.0, 0.0)]
    return nif(
        [
            ("NiBSAnimationNode", root),
            ("NiNode", slide),
            ("NiTriShape", shape("Tri " + name, 3, properties=[4, 5])),
            ("NiTriShapeData", tri_shape_data(v, tris)),
            ("NiTexturingProperty", texturing_property(8)),
            ("NiMaterialProperty", material_property()),
            ("NiStringExtraData", string_extra("NC")),
            ("NiKeyframeController", keyframe_controller(9)),
            ("NiSourceTexture", source_texture(texture)),
            ("NiKeyframeData", u32(0) + key_map(1, keys) + u32(0)),
        ]
    )


def box(name, lo, hi, extra_text=None, texture="tx_test.tga"):
    """A box from corner lo to corner hi, in the model's own space."""
    v = [(x, y, z) for z in (lo[2], hi[2]) for y in (lo[1], hi[1]) for x in (lo[0], hi[0])]
    faces = [(0, 2, 3, 1), (4, 5, 7, 6), (0, 1, 5, 4), (2, 6, 7, 3), (0, 4, 6, 2), (1, 3, 7, 5)]
    tris = [t for a, b, c, d in faces for t in ((a, b, c), (a, c, d))]
    return textured(name, v, tris, extra_text, texture)


def solid(name, vertices, faces, texture):
    """A closed convex shape from its corners and faces (lists of corner
    indexes, in any order round the face); each face is turned to face
    out, as the box's are."""
    center = [sum(v[i] for v in vertices) / len(vertices) for i in range(3)]
    tris = []
    for face in faces:
        a, b, c = (vertices[i] for i in face[:3])
        u = [b[i] - a[i] for i in range(3)]
        w = [c[i] - a[i] for i in range(3)]
        normal = (u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0])
        mid = [sum(vertices[i][k] for i in face) / len(face) - center[k] for k in range(3)]
        if sum(normal[k] * mid[k] for k in range(3)) < 0:
            face = face[::-1]
        tris += [(face[0], face[i], face[i + 1]) for i in range(1, len(face) - 1)]
    return textured(name, vertices, tris, texture=texture)


def ramp(name, foot, top, half_width, height, texture):
    """A wedge rising from its foot edge (z 0) to its top edge (z height),
    both centered on the given (x, y) points, half_width either side."""
    dx, dy = top[0] - foot[0], top[1] - foot[1]
    length = math.hypot(dx, dy)
    sx, sy = -dy / length * half_width, dx / length * half_width  # across the ramp
    v = [
        (foot[0] - sx, foot[1] - sy, 0.0),
        (foot[0] + sx, foot[1] + sy, 0.0),
        (top[0] - sx, top[1] - sy, 0.0),
        (top[0] + sx, top[1] + sy, 0.0),
        (top[0] - sx, top[1] - sy, height),
        (top[0] + sx, top[1] + sy, height),
    ]
    faces = [(0, 1, 5, 4), (2, 3, 5, 4), (0, 1, 3, 2), (0, 2, 4), (1, 3, 5)]
    return solid(name, v, faces, texture)


def grid_floor(name, quads, size):
    """A flat floor at z 0: quads x quads squares of size units, two
    triangles each, centered on the origin."""
    half = quads * size / 2
    v = [
        (x * size - half, y * size - half, 0.0) for y in range(quads + 1) for x in range(quads + 1)
    ]
    tris = []
    for y in range(quads):
        for x in range(quads):
            a = y * (quads + 1) + x
            tris += [(a, a + 1, a + quads + 2), (a, a + quads + 2, a + quads + 1)]
    return textured(name, v, tris, texture="tx_dense.tga")


def sheets(name, count, top, apart, half):
    """Flat sheets above one another, the highest at z top."""
    v, tris = [], []
    for i in range(count):
        z, a = top - i * apart, 4 * i
        v += [(-half, -half, z), (half, -half, z), (half, half, z), (-half, half, z)]
        tris += [(a, a + 1, a + 2), (a, a + 2, a + 3)]
    return textured(name, v, tris, texture="tx_slab.tga")


def color_texture(rgb, other=None):
    """An 8 x 8 DDS of one color, or checkered with other (2 x 2 squares)."""
    pixels = b""
    for y in range(8):
        for x in range(8):
            r, g, b = other if other and (x // 2 + y // 2) % 2 else rgb
            pixels += bytes([b, g, r, 255])  # the helper's masks: B, G, R, A in memory
    return dds(8, 8, None, [pixels])


def book_textures():
    """The journal's book as a mod might have it: pictures twice the size of
    the game's, for tests/game/journal.txt and journalpads.txt. By stem."""
    level = [dxt1_block(0xC54F, 0xC54F, [[0] * 4] * 4) * (w * w // 32) for w in (1024, 512)]
    out = {"tx_menubook": dds(1024, 512, b"DXT1", level)}
    out["tx_menubook_bookmark"] = color_texture((176, 156, 100))
    clear, ink = bytes(4), bytes((20, 30, 60, 255))
    for name in uiskin.book_words():
        width = 256 if "quests_a" in name else 128
        rows = (
            ink if 24 <= y < 40 and x % 8 < 6 else clear for y in range(64) for x in range(width)
        )
        out[f"tx_menu{name}"] = dds(width, 64, None, [b"".join(rows)])
    return out


# The made-up font: debugfont.c's 8 x 8 glyphs (font8x8, public domain),
# twice the size and cut to the columns they use, so it's proportional.
FONT_SIZE = 20.0
FONT_ASCENT = 18.0  # so glyphs are drawn 2 below a line's top
FONT_SCALE = 2
FONT_CELL = 20  # each glyph's cell in the texture
SPACE_ADVANCE = 6.0


def debug_glyphs() -> dict[int, list[int]]:
    """Byte -> the glyph's 8 rows (bit 0 the leftmost pixel)."""
    text = (ROOT / "source" / "gfx" / "debugfont.c").read_text()
    rows = re.findall(r"\{((?:\s*0x[0-9A-Fa-f]{2},?){8})\s*\}", text)
    return {
        0x20 + i: [int(v, 16) for v in re.findall(r"0x([0-9A-Fa-f]{2})", r)]
        for i, r in enumerate(rows)
    }


def test_font() -> tuple[bytes, bytes]:
    """The made-up font's .fnt and .tex: white glyphs on clear."""
    columns, width, height = 16, 16 * FONT_CELL, 8 * FONT_CELL
    pixels = bytearray(width * height * 4)
    glyphs = {}
    for byte, rows in debug_glyphs().items():
        used = [x for x in range(8) if any(r >> x & 1 for r in rows)]
        if not used:  # the space: nothing to draw, only an advance
            glyphs[byte] = (0, 0, 0, 0, 0.0, SPACE_ADVANCE, FONT_ASCENT)
            continue
        cx, cy = (byte % columns) * FONT_CELL, (byte // columns - 2) * FONT_CELL
        lo, hi = used[0], used[-1]
        for y in range(8 * FONT_SCALE):
            for x in range((hi - lo + 1) * FONT_SCALE):
                if rows[y // FONT_SCALE] >> (lo + x // FONT_SCALE) & 1:
                    i = ((cy + y) * width + cx + x) * 4
                    pixels[i : i + 4] = b"\xff\xff\xff\xff"
        w = (hi - lo + 1) * FONT_SCALE
        glyphs[byte] = (cx, cy, w, 8 * FONT_SCALE, 1.0, 1.0, FONT_ASCENT)
    fnt = make_fnt(FONT_SIZE, "test_font", glyphs, (width, height))
    return fnt, make_tex(width, height, bytes(pixels))


TEST_SCRIPT = """Begin TestScript
short count
float half
set count to TestCount + 1
set TestCount to count
set half to TestFloat / 2
set TestFloat to half
set TestLong to TestLong * 2
MessageBox "Count %d, half %.2f, in ^cell" count half
End
"""

ENABLE_SCRIPT = """Begin EnableScript
set TestCount to 100
Enable
set TestCount to 200
End
"""


# Message formats as the Wii's C library prints them (the PC test,
# tests/host/test_scriptvm.cpp, checks the same against OpenMW's).
FORMAT_SCRIPT = """Begin FormatScript
float f
float inf
short s
set f to 2.5
set s to 7
set inf to 100000000000000000000.0
set inf to inf * inf
MessageBox "[%a] [%g] [%+05d] [%f] [%05.1f] [%E]" f f s inf inf f
End
"""

# A long message, to wrap on screen (and not be cut).
LONG_MESSAGE = (
    "This message is far longer than one line of the screen, as many of the game's are: "
    + "it should wrap at spaces and stay inside the screen, every word of it. " * 4
    + "THE END"
)
LONG_SCRIPT = f"""Begin LongScript
MessageBox "{LONG_MESSAGE}"
End
"""

MAIN_SCRIPT = """Begin Main
set TestMain to 1
End
"""

FRAME_COUNTER = """Begin FrameCounter
set TestFrames to TestFrames + 1
set TestPlayerX to player->GetPos x
End
"""

NO_TARGET = """Begin NoTarget
set TestNoTarget to TestNoTarget + 1
if ( GetDisabled == 1 )
    set TestNoTarget to 100
endif
End
"""

BOX_SCRIPT = """Begin BoxScript
short state
set TestBoxRuns to TestBoxRuns + 1
if ( CellChanged == 1 )
    set TestCellChanged to TestCellChanged + 1
endif
set TestDistance to GetDistance player
set TestBoxZ to GetPos z
set TestBoxAngle to GetAngle z
set TestTargetStartX to "test_target"->GetStartingPos x
set TestTargetAngle to "test_target"->GetStartingAngle z
set TestPlayerAngle to player->GetAngle z
set TestRunning to ScriptRunning HelperScript
if ( state == 0 )
    set state to 1
    "test_target"->Disable
    set TestTargetDisabled to "test_target"->GetDisabled
    StartScript HelperScript
endif
End
"""

HELPER_SCRIPT = """Begin HelperScript
set TestHelper to TestHelper + 1
if ( TestHelper >= 5 )
    Disable
    StopScript HelperScript
endif
End
"""

# GetHealth isn't in Guar yet: the script stops there, and says so.
MISSING_SCRIPT = """Begin MissingScript
float health
set TestMissing to TestMissing + 1
set health to GetHealth
set TestMissing to 100
End
"""

# Moves, turns and scales itself a step at a time, then goes to Step Room.
MOVER_SCRIPT = """Begin MoverScript
short step
float x0
float y0
if ( step == 0 )
    set x0 to GetPos x
    set y0 to GetPos y
    SetPos z 500
    set TestMoverZ to GetPos z
    SetAngle z 90
    set TestMoverAngle to GetAngle z
    SetScale 2
    ModScale 0.5
    set TestMoverScale to GetScale
    set step to 1
elseif ( step < 20 )
    Move y 60
    set step to step + 1
elseif ( step == 20 )
    set TestMoverDX to GetPos x
    set TestMoverDX to TestMoverDX - x0
    set TestMoverDY to GetPos y
    set TestMoverDY to TestMoverDY - y0
    SetAtStart
    set TestMoverBackX to GetPos x
    set TestMoverBackZ to GetPos z
    set TestMoverBackAngle to GetAngle z
    set step to 21
elseif ( step < 40 )
    Rotate z 90
    set step to step + 1
elseif ( step == 40 )
    set TestMoverRotated to GetAngle z
    set step to 41
    PositionCell 0 0 0 0 "Step Room"
endif
End
"""

# Run from the console (tests/game/moves.txt): moving the player.
PLAYER_MOVE = """Begin PlayerMove
player->SetPos x 50
player->SetAngle z 45
set TestPlayerAngle to player->GetAngle z
End
"""

PLAYER_POSITION = """Begin PlayerPosition
player->Position -12288 -69632 0 90
End
"""

PLAYER_ANGLE = """Begin PlayerAngle
set TestPlayerAngle to player->GetAngle z
End
"""

PLAYER_POSITION_CELL = """Begin PlayerPositionCell
player->PositionCell 0 0 0 180 "Step Room"
End
"""

# Two teleports in one run, the second to an exterior the pack hasn't:
# the first still happens (tests/game/moves.txt).
PLAYER_POSITION_TWICE = """Begin PlayerPositionTwice
player->PositionCell 0 0 0 180 "Step Room"
player->Position 999999 999999 0 0
End
"""

# More global scripts started in one run than the scripts arena holds
# (SCRIPTSTORE_MAX): they all run (tests/game/scripts.txt).
FILL_SCRIPTS = 300


def fill_script(i):
    return f"""Begin Fill{i:03}
set TestFilled to TestFilled + 1
StopScript Fill{i:03}
End
"""


FILL_STARTER = (
    "Begin FillStarter\n"
    + "".join(f"StartScript Fill{i:03}\n" for i in range(FILL_SCRIPTS))
    + "StopScript FillStarter\nEnd\n"
)

# A complaint every frame (StopScript of a script the pack hasn't): said
# once, not every frame (tests/game/scripts.txt).
REPORT_EVERY = """Begin ReportEvery
StopScript NoSuchScript
set TestReports to TestReports + 1
End
"""

# An object in another cell, named by a script run in Test Room: found
# through pack/farrefs.bin, and disabled there (tests/game/scripts.txt).
FAR_CHECK = """Begin FarCheck
"far_crate"->Disable
set TestFarZ to "far_crate"->GetPos z
set TestFarDist to "far_crate"->GetDistance player
End
"""

# A MessageBox with buttons, answered with the controller: MenuMode while
# it's open, game time and the world waiting (the player lifted into the
# air doesn't fall, the stick doesn't walk), and GetButtonPressed giving
# the button once (tests/game/scripts.txt).
BUTTON_CHECK = """Begin ButtonCheck
short state
short pressed
float x0
float y0
float z0
float dx
float dy
if ( state == 0 )
    MessageBox "Which way, outlander?" "North" "South" "East" "West"
    set state to 1
    set TestButtonHour to GameHour
    set x0 to player->GetPos x
    set y0 to player->GetPos y
    set z0 to player->GetPos z
    set z0 to z0 + 100
    player->SetPos z z0
    return
endif
set pressed to GetButtonPressed
if ( pressed == -1 )
    set TestButtonMenu to MenuMode
    return
endif
set TestButton to pressed
set TestButtonAgain to GetButtonPressed
set TestButtonWait to GameHour - TestButtonHour
set dx to player->GetPos x
set dx to dx - x0
set dy to player->GetPos y
set dy to dy - y0
set TestButtonMoved to dx * dx + dy * dy
set dx to player->GetPos z
set TestButtonFell to z0 - dx
StopScript ButtonCheck
End
"""

# Teleporting as MWScript (tests/game/console.txt runs them).
CONSOLE_COC = """Begin ConsoleCoc
COC "Step Room"
End
"""

CONSOLE_COE = """Begin ConsoleCoe
COE -2 -9
End
"""

BAD_SCRIPT = """Begin BadScript
float roll
short marker
set TestBad to TestBad + 1
set marker to 7
set roll to Random -1
set TestBad to 100
End
"""


def global_record(name, kind, value):
    return named("GLOB", name, sub("FNAM", kind.encode()), sub("FLTV", struct.pack("<f", value)))


def npc_skeleton():
    """NPC Room's xbase_anim.nif: a Bounding Box 60 x 60 x 128 standing on
    the origin; Bip01 > Bone Low (80 up) > Head (80 up), and Bip01 > Chest
    (80 up), the node the chest part needs (OpenMW skips a part whose node
    the skeleton hasn't, even a skinned one)."""
    bounds = u32(1) + f32(0, 0, 64) + f32(*IDENTITY) + f32(30, 30, 64)

    def bone(name, children, z):
        out = object_net(name) + u16(0x0C) + f32(0, 0, z) + f32(*IDENTITY) + f32(1.0)
        return out + f32(0, 0, 0) + links() + boolean(False) + links(*children) + links()

    return nif(
        [
            ("NiNode", node("base_anim.NIF", children=[1, 2])),
            ("NiNode", node("Bounding Box", bounds=bounds)),
            ("NiNode", bone("Bip01", [3, 5], 0.0)),
            ("NiNode", bone("Bone Low", [4], 80.0)),
            ("NiNode", bone("Head", [], 80.0)),
            ("NiNode", bone("Chest", [], 80.0)),
        ]
    )


def wanders(distance, *idles):
    """An AI_W: how far, and the chances of idle2, idle3, ..."""
    chances = bytes(idles) + bytes(8 - len(idles))
    return sub("AI_W", struct.pack("<hhB", distance, 5, 0) + chances + b"\1")


def travels(x, y, z):
    """An AI_T that repeats."""
    return sub("AI_T", struct.pack("<3fB3x", x, y, z, 1))


NOWHERE = (3.4028234663852886e38,) * 3  # FLT_MAX: a package without a place


def follows(who, tag="AI_F", to=NOWHERE):
    """An AI_F (or an AI_E: leads), for as long as it takes, once."""
    return sub(tag, struct.pack("<3fh32sBx", *to, 0, who.encode(), 0))


def says_hello(setting, cls="Talker"):
    """Their class, and an AIDT with their Hello setting (HELLO_LINE)."""
    return sub("CNAM", zstring(cls)), sub("AIDT", struct.pack("<H10x", setting))


# INFO DATA: a voice's, no disposition, any rank, sex and player's rank
HELLO_LINE = Record(
    "INFO",
    0,
    [
        sub("INAM", zstring("1")),
        sub("PNAM", zstring("")),
        sub("NNAM", zstring("")),
        sub("DATA", struct.pack("<iibbbb", 1, 0, -1, -1, -1, 0)),
        sub("CNAM", zstring("Talker")),
        sub("NAME", b"Hello."),
    ],
)


def topic(title, kind, *infos):
    """A topic of the dialogue (ESM::Dialogue::Type) and what's said on it,
    each line after the one before (PNAM; without one it would go first)."""
    ids = ["", *(info.string("INAM") for info in infos), ""]
    for i, info in enumerate(infos):
        info.subrecords[1:3] = [sub("PNAM", zstring(ids[i])), sub("NNAM", zstring(ids[i + 2]))]
    return [named("DIAL", title, sub("DATA", bytes([kind]))), *infos]


def says(number, text, does="", who="", rules=(), liking=0, *extra):
    """A line of a topic: its number, its text, what it does (a script), who
    says it, what it asks for (SCVR rules and their values), how much they
    must like the player."""
    subs = [
        sub("INAM", zstring(str(number))),
        sub("PNAM", zstring("")),
        sub("NNAM", zstring("")),
        sub("DATA", struct.pack("<iibbbb", 0, liking, -1, -1, -1, 0)),
    ]
    if who:
        subs.append(sub("ONAM", zstring(who)))
    subs.append(sub("NAME", text.encode("cp1252")))
    for rule, value in rules:
        subs += [sub("SCVR", rule.encode()), sub("INTV", struct.pack("<i", value))]
    if does:
        subs.append(sub("BNAM", does.encode("cp1252")))
    return Record("INFO", 0, subs + list(extra))


LONG_STORY = (
    "It began on a day like any other, as these things do. My grandmother, who kept guars on the "
    "slopes above the town, went out before dawn to look for one that had strayed, and found it "
    "by the water, with its nose in the reeds, staring at something that shone. She was not a "
    "fearful woman. She walked right up to it, and what do you think it was? A ring? No. A "
    "lantern, still lit, and nobody near it for miles. She kept it all her life, and it never "
    "went out until the night she died. The guar was never the same either."
)
SERA, NOB, PARROT = "test_npc_sera", "test_npc_gruff", "test_parrot"
TRADER = "test_npc_trader"
HAS_RING, HAS_GOLD = "05IX3Test_Ring", "05IX3gold_001"  # at least so many
SELLS_RING = """player->RemoveItem "Gold_001" 30
player->AddItem "test_ring" 1
RemoveItem "test_ring" 1
AddItem "Gold_001" 30"""
EDGE = "test_npc_edge"  # a step over the border of 20, 20, which is in Test Region
CHOICE, TALKED = "01500", "01630"  # what a line asks: = 1 or 2; have they talked?
WEATHER = "01590"  # = 0: it's clear; false indoors, whatever it is
TOLD = "03sX0told"  # NOB_SCRIPT's variable
# Other scripts' variables, which an answer sets: those of someone there, of
# someone in another room, and of a script that isn't running yet.
SPREADS = f'\r\nset "{NOB}".told to 1\r\nset "test_npc_orderly".step to 7\r\nset Hearsay.heard to 3'
MANY = 12
WAYS, WAY_NAME = 5, "by the Old Road and over the Long Bridge"
TALKS = [
    *topic(
        "Greeting 1",
        2,
        says(101, "Back again, %PCRace?", who=SERA, rules=[(TALKED, 1)]),
        says(
            102,
            "Good day, %PCRace. I'm %Name, %Class and %Rank of the %Faction. Ask me about the "
            "little secret, or for a long story.",
            who=SERA,
        ),
        says(107, "So she told you.", who=NOB, rules=[(TOLD, 1)]),
        says(103, "What.", who=NOB),
        says(109, "Squawk! Clear skies!", who=PARROT, rules=[(WEATHER, 0)]),
        says(104, "Squawk! Little secret! Little secret!", who=PARROT),
        says(105, "It's wild out here.", who=EDGE, rules=[("0BXX0Test Region", 1)]),
        says(106, "It's a fine region.", who=EDGE),
        says(108, "I'm dead.", "set TestHearsay to 42", who="test_npc_dead"),
        says(301, "That ring suits you.", who=TRADER, rules=[(HAS_RING, 1)]),
        says(302, "A silver ring for 30 gold? Or do you need alms?", who=TRADER),
    ),
    *topic(
        "silver ring",
        0,
        says(311, "It's yours.", SELLS_RING, TRADER, [(HAS_GOLD, 30)]),
        says(312, "Not with what you have.", who=TRADER),
    ),
    *topic(
        "alms",
        0,
        says(321, "You have enough.", who=TRADER, rules=[(HAS_GOLD, 30)]),
        says(322, "Here.", 'player->AddItem "Gold_005" 25', TRADER),
    ),
    *topic(
        "little secret",
        0,
        says(111, "You know it already.", who=SERA, rules=[("04JX3TestSecret", 10)]),
        says(
            112,
            "It's under the loose board.",
            'Journal "TestSecret" 10\r\nModDisposition 10' + SPREADS,
            SERA,
            [(CHOICE, 1)],
        ),
        says(113, "Then don't ask.", "Goodbye", SERA, [(CHOICE, 2)]),
        says(114, "Can you keep one?", 'Choice "I can" 1 "No" 2', SERA),
        says(115, "There's none I'd tell.", who=NOB, liking=50),
        says(116, "Squawk!", who=PARROT),
    ),
    # ShowMap is one Guar doesn't have yet: the rest is done all the same.
    *topic(
        "long story",
        0,
        says(
            121,
            LONG_STORY,
            'ShowMap "Talk Room"\r\nMessageBox "She sighs."\r\nAddTopic "hidden thing"',
            SERA,
        ),
    ),
    *topic("loose board", 0, says(131, "The one by the wall.", who=SERA)),
    *topic("hidden thing", 0, says(141, "Nobody speaks of it: a script told you.", who=SERA)),
    # Its choices don't fit in the window with it.
    *topic(
        "patience",
        0,
        says(171, "So you had it.", who=NOB, rules=[("01500", 6)]),
        says(
            172,
            LONG_STORY + " " + LONG_STORY,
            'Choice "One" 1 "Two" 2 "Three" 3 "Four" 4 "Five" 5 "Six" 6',
            NOB,
        ),
    ),
    *topic("Info Refusal", 3, says(151, "Not for the likes of you.")),
    *topic(
        "TestSecret",
        4,
        says(161, "The Loose Board", "", "", (), 0, sub("QSTN", b"\1")),
        says(162, "Old Sera told me where to look.", liking=10),
        says(163, "I found it.", "", "", (), 100, sub("QSTF", b"\1")),
    ),
    # Two quests of one name, one without, and one with much to read
    # (tests/game/journal.txt).
    *topic(
        "TestErrand",
        4,
        says(181, "An Errand", "", "", (), 0, sub("QSTN", b"\1")),
        says(182, "%Name sent me on an errand about the little secret.", liking=10),
        says(183, "The errand is done.", "", "", (), 20, sub("QSTF", b"\1")),
    ),
    *topic(
        "TestErrand2",
        4,
        says(184, "an errand", "", "", (), 0, sub("QSTN", b"\1")),
        says(185, "There was more to the errand.", liking=5),
        says(186, "The errand begins again.", "", "", (), 30, sub("QSTR", b"\1")),
    ),
    *topic("TestQuiet", 4, says(187, "Nothing came of it.", liking=1)),
    *topic(
        "TestMany",
        4,
        says(190, "Many Things", "", "", (), 0, sub("QSTN", b"\1")),
        *[
            says(190 + i, f"Thing number {i}. {LONG_STORY[: 90 * (i % 5)].strip()}", liking=i)
            for i in range(1, MANY + 1)
        ],
    ),
    # Names that go over more than one line of the journal's list.
    *[
        record
        for i in range(1, WAYS + 1)
        for record in topic(
            f"TestWay{i}",
            4,
            says(230 + 2 * i, f"A Way {i}, {WAY_NAME}", "", "", (), 0, sub("QSTN", b"\1")),
            says(231 + 2 * i, "Which way was it?", liking=1),
        )
    ],
]


def walk_groups(at, stride):
    """Text keys and tracks for the groups who walks needs, from time at: a
    bow (idle2), a step stride units long (and a second), turning, a step two
    and a half times as long, running, and another bow (idle3): 12 seconds.
    Returns (keys, Bip01's translations, the lower bone's turns)."""
    names = ("Idle2", "WalkForward", "TurnLeft", "TurnRight", "RunForward", "Idle3")
    keys = [
        (at + 2.0 * i + end, f"{name}: {what}")
        for i, name in enumerate(names)
        for end, what in ((0.0, "Start"), (1.0, "Stop"))
    ]
    moves = [(at, 0, 0, 0), (at + 2, 0, 0, 0), (at + 3, 0, stride, 0), (at + 3.5, 0, 0, 0)]
    moves += [(at + 8, 0, 0, 0), (at + 9, 0, 2.5 * stride, 0), (at + 9.5, 0, 0, 0)]
    turns = [(at, 0), (at + 0.5, 50), (at + 1, 0), (at + 2, -25), (at + 2.5, 25), (at + 3, -25)]
    turns += [(at + 4, 0), (at + 8, -40), (at + 8.5, 40), (at + 9, -40), (at + 10, 0)]
    return keys, moves, turns + [(at + 10.5, -50), (at + 11, 0)]


def has(*things):
    """What someone, or a container, starts with (NPCO): an item or a list of
    them, and how many (below 0: a shop's, restocked)."""
    return [
        sub("NPCO", struct.pack("<i", count) + name.encode().ljust(32, b"\0"))
        for name, count in things
    ]


def npc_record(obj, health, *extra, liking=0, rank=0):
    """An NPC of Test Race wearing test_head; NPDT (52 bytes): level,
    attributes, skills, health (0: it starts dead), then how much they like
    people, and their rank in their faction."""
    npdt = struct.pack("<h8B27BxHHHBxbxi", 1, *[40] * 8, *[10] * 27, health, 0, 0, liking, rank, 0)
    return named(
        "NPC_",
        obj,
        sub("RNAM", zstring("Test Race")),
        sub("BNAM", zstring("test_head")),
        sub("FLAG", struct.pack("<i", 0)),
        sub("NPDT", npdt),
        *extra,
    )


def door_record(obj, model, name):
    return named("DOOR", obj, sub("MODL", zstring(model)), sub("FNAM", zstring(name)))


def splash_picture() -> bytes:
    red, green, blue, white = (255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 255)
    return tga(
        64,
        64,
        [
            (red if x < 32 else green) if y < 32 else (blue if x < 32 else white)
            for y in range(64)
            for x in range(64)
        ],
    )


# As the game's scripts tell people what to do: each step begins once the last
# is done, which GetAIPackageDone says for one frame. She counts how often it
# does, and says what she's at.
ORDERLY_SCRIPT = """begin OrderlyScript
short step

set TestOrdersKind to GetCurrentAIPackage
if ( GetAIPackageDone == 1 )
    set TestOrdersDone to TestOrdersDone + 1
endif

if ( step == 0 )
    if ( TestOrdersDone == -1 )
        AITravel 450 700 0
        set TestOrdersDone to 0
        set step to 1
    endif
elseif ( step == 1 )
    if ( TestOrdersDone == 1 )
        AITravel 450 300 0
        set step to 2
    endif
elseif ( step == 2 )
    if ( TestOrdersDone == 2 )
        AIWander 0 0 0 0 100 0 0 0 0 0 0 0
        set step to 3
    endif
endif
end
"""


# Told from another cell: Walk Room's stander.
FAR_ORDER = """begin FarOrder
"test_npc_stander"->AITravel 300 700 0
StopScript FarOrder
end
"""


# Sends three whose cells aren't loaded: a follower, one from outside, and one
# to another spot of her own cell.
SEND_AFAR = """begin SendAfar
"test_npc_friend"->PositionCell 300 200 0 0 "Hello Room"
"test_npc_shy"->PositionCell -300 200 0 0 "Hello Room"
"test_npc_orderly"->PositionCell 450 500 0 0 "Errand Room"
StopScript SendAfar
end
"""


WRITE_MANY = f"""begin WriteMany
short n
while ( n < {MANY} )
    set n to n + 1
    Journal TestMany n
endwhile
StopScript WriteMany
end
"""


FRIEND_SCRIPT = """begin FriendScript
set TestFriendRuns to TestFriendRuns + 1
end
"""

SHY_SCRIPT = """begin ShyScript
short stayoutside
set stayoutside to 1
end
"""

NOB_SCRIPT = """begin NobScript
short told
end
"""

TRADER_SCRIPT = """begin TraderScript
short gave
set TestRings to ( player->GetItemCount "test_ring" )
if ( TestRings > 0 )
    if ( gave == 0 )
        AddItem "test_token" 2
        set gave to 1
    endif
endif
end
"""
TOKEN_SCRIPT = """begin TokenScript
end
"""

HEARSAY = """begin Hearsay
short heard
set TestHearsay to heard
StopScript Hearsay
end
"""


def old_save() -> bytes:
    """A world saved with an older pack, for tests/game/oldsave.txt (docs/
    formats.md, ".gws"): Company Room's friend and pal are out in 20, 20. The
    friend's model isn't in this pack, and pal's part of the room's file is
    one it can't read. Walk Room's walker is there too, 300 east of them, on
    its way 400 north: its part is a .gcl of version 8, which can still be
    read (who greets the player came with 9)."""
    here = [[1.0, 0.0, 0.0, ROW_X], [0.0, 1.0, 0.0, ROW_Y], [0.0, 0.0, 1.0, 0.0]]
    friend = Placed(
        here, (ROW_X, ROW_Y, 60.0), 80.0, (0, 532), "test_npc_friend", actor=True, npc=True,
        box=((29.0, 28.0, 66.0), (0.0, 0.0, 66.0), False),
    )  # fmt: skip
    looks = CellFile("", "", True, models={"meshes/npcs/nobody.gmd": [friend]})
    x = ROW_X + 300.0
    north = Package(TRAVEL, position=(x, ROW_Y + 400.0, 0.0))
    walker = Placed(
        [[1.0, 0.0, 0.0, x], *here[1:]], (x, ROW_Y, 80.0), 100.0, (0, 481), "test_walker",
        actor=True, box=((40.0, 10.0, 80.0), (0.0, 0.0, 80.0), True), settles=True,
        stats=Stats(150.0, 150.0, 75.0, 0.0, WALKS, (north,)),
    )  # fmt: skip
    walks = CellFile("", "", True, models={"meshes/r/xtest_walker.gmd": [walker]})
    older = bytearray(write_gcl(exterior(20, 20), walks, None))
    struct.pack_into(">H", older, 4, 8)  # the version
    parts = {  # each one's own cell, where they are now, and their part of its file
        532: (b"Company Room", ROW_X, write_gcl(exterior(20, 20), looks, None)),
        533: (b"Company Room", ROW_X, b"GCEL"),
        481: (b"Walk Room", x, bytes(older)),
    }
    save = struct.pack(">4sHHI", b"GWST", 2, 0, len(parts))
    for number, (_, at, _) in parts.items():  # moved (4), and to another cell (8)
        save += struct.pack(">IHH10f", number, 0, 4 | 8, at, ROW_Y, 0, 0, 0, 0, 1, 0, 0, 0)
    save += struct.pack(">4sHHI", b"GWSO", 1, 0, 0)
    save += struct.pack(">4sHHI", b"GWSA", 1, 0, len(parts))
    for number, (home, _, part) in parts.items():
        save += struct.pack(">IHH", number, 0, len(part))
        save += struct.pack(">Hhh128s", 1, 0, 0, home)
        save += struct.pack(">Hhh128s", 0, 20, 20, b"") + part
    return save


def main(out: Path) -> None:
    meshes = out / "meshes" / "t"
    meshes.mkdir(parents=True, exist_ok=True)
    (out / "textures").mkdir(exist_ok=True)
    textures = {
        "tx_test": color_texture((200, 140, 90), (150, 100, 60)),  # the land, checkered
        # where there's no land (blended into at the edges of the land there is)
        "_land_default": color_texture((120, 150, 90)),
        "tx_floor": color_texture((110, 110, 120)),
        "tx_door": color_texture((150, 90, 40)),
        "tx_slab": color_texture((60, 170, 80)),
        "tx_nc": color_texture((200, 60, 60)),
        "tx_dense": color_texture((150, 90, 200)),
        "tx_painting_test": color_texture((40, 60, 160)),  # pack build's canvas goes on one
        "tx_banner": color_texture((200, 160, 40)),  # the skinned banner
        "tx_banner_anim": color_texture((200, 60, 160)),  # the animated one
        "tx_slider": color_texture((60, 180, 220)),  # the sliding box
        "tx_beast": color_texture((90, 200, 120)),  # Creature Room's creatures
        "tx_biped": color_texture((230, 230, 230)),
        "tx_npc": color_texture((220, 140, 90)),  # NPC Room's NPC
        **book_textures(),
    }
    for stem, data in textures.items():
        (out / "textures" / f"{stem}.dds").write_bytes(data)
    models = {
        "floor": box("Floor", (-1024, -1024, -64), (1024, 1024, 0), texture="tx_floor.tga"),
        "door": box("Door", (-48, -8, 0), (48, 8, 160), texture="tx_door.tga"),
        # its hinge is the origin
        "slab": box("Slab", (0, -4, 0), (70, 4, 140), texture="tx_slab.tga"),
        "nc_door": box(
            "NoCollision", (-48, -8, 0), (48, 8, 160), extra_text="NC", texture="tx_nc.tga"
        ),
        "dense": grid_floor("Dense", 64, 32.0),
        "pile": sheets("Pile", 100, -300.0, 20.0, 200.0),
        # a painting, placed twice: pack build gives one of them its canvas
        # skinned, bent by its bones (Step Room, high up: tests/game/shots)
        "furn_banner_test": skinned_banner("Banner", "tx_banner.tga"),
        # animated by themselves (AutoPlay), beside it (tests/game/anim.txt)
        "furn_banner_anim": skinned_banner("AnimBanner", "tx_banner_anim.tga", animated=True),
        "furn_slider_test": sliding_box("Slider", "tx_slider.tga"),
        "furn_painting_test": box(
            "Painting", (-64, -2, 0), (64, 2, 128), texture="tx_painting_test.tga"
        ),
        # Step Room's, placed at its middle (tests/game/physics.txt)
        "step30": box("Step30", (-60, 150, 0), (60, 450, 30), texture="tx_slab.tga"),
        "step50": box("Step50", (150, -60, 0), (450, 60, 50), texture="tx_nc.tga"),
        # Errand Room's wall, as placed there
        "wall_left": box("WallLeft", (300, -8, 0), (645, 8, 300), texture="tx_slab.tga"),
        "wall_right": box("WallRight", (755, -8, 0), (1024, 8, 300), texture="tx_slab.tga"),
        "ramp30": ramp(
            "Ramp30", (0, -150), (0, -450), 60, 300 * math.tan(math.radians(30)), "tx_dense.tga"
        ),
        "ramp60": ramp(
            "Ramp60", (-150, 0), (-250, 0), 60, 100 * math.tan(math.radians(60)), "tx_door.tga"
        ),
    }
    for stem, data in models.items():
        (meshes / f"{stem}.nif").write_bytes(data)
    # The first-person skeleton: Bip01 50 up in the file, 60 at the start of
    # idle (and 64 at its end); the neck 50 above it; the head (0, 5, 12).
    (out / "meshes" / "xbase_anim.1st.nif").write_bytes(skeleton_nif(head=(0.0, 5.0, 12.0)))
    idle = keyframe_data(translations=[(0, 5, 7, 60), (2, 5, 7, 64)])
    (out / "meshes" / "xbase_anim.1st.kf").write_bytes(kf_nif(IDLE_KEYS, [("Bip01", idle)]))
    # Creature Room's creatures (the docstring)
    creatures = out / "meshes" / "r"
    creatures.mkdir(exist_ok=True)
    (creatures / "test_beast.nif").write_bytes(
        box("Wrong", (-40, -10, 0), (40, 10, 160), texture="tx_nc.tga")
    )
    (creatures / "xtest_beast.nif").write_bytes(
        skinned_banner("Beast", "tx_beast.tga", top_bone="Bip01", upright=True)
    )
    beast_keys = [
        (0.0, "Walk: Start"),
        (1.0, "Walk: Stop"),
        (2.0, "Idle: Start"),
        (2.5, "Idle: Loop Start"),
        (4.0, "Idle: Loop Stop"),
        (4.5, "Idle: Stop"),
        (5.0, "Death1: Start"),
        (6.0, "Death1: Stop"),
        (7.0, "SwimDeath: Start"),
        (8.0, "SwimDeath: Stop"),
    ]
    beast_root = keyframe_data(
        translations=[(0, 0, 0, 0), (1, 300, 0, 0), (2, 0, 0, 0), (3.25, 40, 0, 20), (4.5, 0, 0, 0)]
    )
    # the death: the upper half folds over, 90 degrees, and stays; the other
    # way in water
    turns = ((0, 0), (1, 0), (2.5, 60), (3.25, -60), (4, 60), (5, 0), (6, 90), (7, 0), (8, -90))
    beast_swing = keyframe_data(rotations=[(t,) + y_turn(a) for t, a in turns])
    (creatures / "xtest_beast.kf").write_bytes(
        kf_nif(beast_keys, [("Bip01", beast_root), ("Bone Low", beast_swing)], stop=8.0)
    )
    (creatures / "test_biped.nif").write_bytes(
        skinned_banner("Biped", "tx_biped.tga", top_bone="Bip01", upright=True)
    )
    # bipeds' and NPCs' idle, and a death (dead NPCs: the upper half folded
    # over 90 degrees, as the beast's)
    walk_keys, walk_moves, walk_turns = walk_groups(5.0, 100)
    turns = [(0, 60), (1, -60), (2, 60), (3, 0), (4, 90), *walk_turns]
    biped_swing = keyframe_data(rotations=[(t,) + y_turn(a) for t, a in turns])
    biped_root = keyframe_data(translations=[(0, 0, 0, 0), *walk_moves])
    biped_keys = [(0.0, "Idle: Start"), (2.0, "Idle: Stop")]
    biped_keys += [(3.0, "Death1: Start"), (4.0, "Death1: Stop"), *walk_keys]
    (out / "meshes" / "xbase_anim.kf").write_bytes(
        kf_nif(biped_keys, [("Bip01", biped_root), ("Bone Low", biped_swing)], stop=17.0)
    )

    # Walk Room's creature (the docstring): as test_beast, with a walk
    (creatures / "test_walker.nif").write_bytes(
        box("Wrong", (-40, -10, 0), (40, 10, 160), texture="tx_nc.tga")
    )
    (creatures / "xtest_walker.nif").write_bytes(
        skinned_banner("Walker", "tx_beast.tga", top_bone="Bip01", upright=True)
    )
    walk_keys, walk_moves, walk_turns = walk_groups(2.0, 60)
    (creatures / "xtest_walker.kf").write_bytes(
        kf_nif(
            [(0.0, "Idle: Start"), (1.0, "Idle: Stop"), *walk_keys],
            [
                ("Bip01", keyframe_data(translations=[(0, 0, 0, 0), *walk_moves])),
                ("Bone Low", keyframe_data(rotations=[(t,) + y_turn(a) for t, a in walk_turns])),
            ],
            stop=14.0,
        )
    )

    # NPC Room's NPC (the docstring): base_anim's skeleton, wearing its
    # race's skinned chest and the head its record names
    (out / "meshes" / "xbase_anim.nif").write_bytes(npc_skeleton())
    bodies = out / "meshes" / "b"
    bodies.mkdir(exist_ok=True)
    (bodies / "test_chest.nif").write_bytes(
        skinned_banner("Chest", "tx_npc.tga", top_bone="Bip01", upright=True, facing_north=True)
    )
    (bodies / "test_head.nif").write_bytes(
        box("Head", (-20, -20, 0), (20, 20, 40), texture="tx_npc.tga")
    )

    def door_to(obj, number, pos, dest_cell, dest_pos, dest_yaw, lock=0, rot_z=0.0):
        group = placed(
            number, obj, pos, rot=(0.0, 0.0, rot_z), door_to=(dest_cell, dest_pos, dest_yaw)
        )
        if lock:
            group.append(sub("FLTV", struct.pack("<i", lock)))
        return group

    out_dest = (X0, Y0 - 300.0, 0.0)
    # RADT: skill and attribute bonuses, then height and weight (man,
    # woman), then flags (1: playable). A man is 1.1 tall and 0.9 wide, so
    # a test sees both kept when he's moved (tests/game/npcs.txt).
    radt = bytes(120) + struct.pack("<4fi", 1.1, 1.0, 0.9, 1.0, 1)
    records = [
        global_record("TestCount", "s", 5.0),
        global_record("TestFloat", "f", 3.0),
        global_record("TestLong", "l", 70000.0),
        global_record("TestShortWrap", "s", 40000.0),
        script("TestScript", TEST_SCRIPT),
        script("EnableScript", ENABLE_SCRIPT),
        script("FormatScript", FORMAT_SCRIPT),
        script("LongScript", LONG_SCRIPT),
        script("OrderlyScript", ORDERLY_SCRIPT),
        script("FarOrder", FAR_ORDER),
        script("SendAfar", SEND_AFAR),
        script("WriteMany", WRITE_MANY),
        script("FriendScript", FRIEND_SCRIPT),
        script("ShyScript", SHY_SCRIPT),
        script("NobScript", NOB_SCRIPT),
        script("Hearsay", HEARSAY),
        script("TraderScript", TRADER_SCRIPT),
        script("TokenScript", TOKEN_SCRIPT),
        *[
            global_record(name, kind, 0.0)
            for name, kind in (
                ("TestMain", "s"),
                ("TestRings", "s"),
                ("TestFrames", "l"),
                ("TestPlayerX", "f"),
                ("TestNoTarget", "s"),
                ("TestBoxRuns", "l"),
                ("TestCellChanged", "s"),
                ("TestDistance", "f"),
                ("TestBoxZ", "f"),
                ("TestRunning", "s"),
                ("TestTargetDisabled", "s"),
                ("TestHelper", "s"),
                ("TestBad", "s"),
                ("TestMissing", "s"),
                ("TestBoxAngle", "f"),
                ("TestTargetStartX", "f"),
                ("TestTargetAngle", "f"),
                ("TestPlayerAngle", "f"),
                ("TestMoverZ", "f"),
                ("TestMoverAngle", "f"),
                ("TestMoverScale", "f"),
                ("TestMoverDX", "f"),
                ("TestMoverDY", "f"),
                ("TestMoverBackX", "f"),
                ("TestMoverBackZ", "f"),
                ("TestMoverBackAngle", "f"),
                ("TestMoverRotated", "f"),
                ("TestFilled", "s"),
                ("TestFriendRuns", "l"),
                ("TestFarZ", "f"),
                ("TestFarDist", "f"),
                ("TestReports", "s"),
                ("TestButton", "s"),
                ("TestButtonAgain", "s"),
                ("TestButtonMenu", "s"),
                ("TestButtonHour", "f"),
                ("TestButtonWait", "f"),
                ("TestButtonMoved", "f"),
                ("TestButtonFell", "f"),
                ("TestOrdersDone", "s"),
                ("TestOrdersKind", "s"),
                ("TestHearsay", "s"),
            )
        ],
        # The calendar, as Morrowind.esm starts it: 9 in the morning,
        # 16 Last Seed 427, at 30 game seconds a second
        global_record("GameHour", "f", 9.0),
        global_record("DaysPassed", "s", 1.0),
        global_record("Day", "s", 16.0),
        global_record("Month", "s", 7.0),
        global_record("Year", "s", 427.0),
        global_record("TimeScale", "f", 30.0),
        script("Main", MAIN_SCRIPT),
        script("FrameCounter", FRAME_COUNTER),
        script("NoTarget", NO_TARGET),
        script("BoxScript", BOX_SCRIPT),
        script("HelperScript", HELPER_SCRIPT),
        script("BadScript", BAD_SCRIPT),
        script("MissingScript", MISSING_SCRIPT),
        script("MoverScript", MOVER_SCRIPT),
        script("PlayerMove", PLAYER_MOVE),
        script("PlayerPosition", PLAYER_POSITION),
        script("PlayerAngle", PLAYER_ANGLE),
        script("PlayerPositionCell", PLAYER_POSITION_CELL),
        script("PlayerPositionTwice", PLAYER_POSITION_TWICE),
        script("FillStarter", FILL_STARTER),
        *[script(f"Fill{i:03}", fill_script(i)) for i in range(FILL_SCRIPTS)],
        script("ReportEvery", REPORT_EVERY),
        script("FarCheck", FAR_CHECK),
        script("ButtonCheck", BUTTON_CHECK),
        named("STAT", "far_crate", sub("MODL", zstring("t\\door.nif"))),
        script("ConsoleCoc", CONSOLE_COC),
        script("ConsoleCoe", CONSOLE_COE),
        named(
            "ACTI",
            "test_mover",
            sub("MODL", zstring("t\\door.nif")),
            sub("SCRI", zstring("MoverScript")),
        ),
        named("SSCR", "FrameCounter", sub("DATA", zstring("1"))),
        named("SSCR", "NoTarget", sub("DATA", zstring("2"))),
        named(
            "ACTI",
            "test_box",
            sub("MODL", zstring("t\\door.nif")),
            sub("SCRI", zstring("BoxScript")),
        ),
        named(
            "ACTI",
            "test_bad",
            sub("MODL", zstring("t\\door.nif")),
            sub("SCRI", zstring("BadScript")),
        ),
        named("STAT", "test_target", sub("MODL", zstring("t\\door.nif"))),
        named(
            "ACTI",
            "test_missing",
            sub("MODL", zstring("t\\door.nif")),
            sub("SCRI", zstring("MissingScript")),
        ),
        named("RACE", "Test Race", sub("FNAM", zstring("Test Race")), sub("RADT", radt)),
        named(
            "NPC_",
            "player",
            sub("RNAM", zstring("Test Race")),
            sub("FLAG", struct.pack("<i", 0)),
            *has(("test_shirt", 1), ("Gold_001", 10)),
        ),
        named("STAT", "test_floor", sub("MODL", zstring("t\\floor.nif"))),
        named("STAT", "test_painting", sub("MODL", zstring("t\\furn_painting_test.nif"))),
        named("STAT", "test_banner", sub("MODL", zstring("t\\furn_banner_test.nif"))),
        named("STAT", "test_banner_anim", sub("MODL", zstring("t\\furn_banner_anim.nif"))),
        named("STAT", "test_slider", sub("MODL", zstring("t\\furn_slider_test.nif"))),
        named("STAT", "dense_floor", sub("MODL", zstring("t\\dense.nif"))),
        # FLAG: 0x08 (every Bethesda actor's), 0x01 bipedal; XSCL: the record's scale
        named(
            "CREA",
            "test_beast",
            sub("MODL", zstring("r\\test_beast.nif")),
            sub("FLAG", struct.pack("<I", 0x08)),
            sub("XSCL", struct.pack("<f", 1.5)),
        ),
        named(
            "CREA",
            "test_biped",
            sub("MODL", zstring("r\\test_biped.nif")),
            sub("FLAG", struct.pack("<I", 0x09)),
        ),
        # 0x20: it flies; NPDT's health (at 40) 0: it starts dead
        named(
            "CREA",
            "test_flier",
            sub("MODL", zstring("r\\test_beast.nif")),
            sub("FLAG", struct.pack("<I", 0x28)),
        ),
        named(
            "CREA",
            "test_beast_dead",
            sub("MODL", zstring("r\\test_beast.nif")),
            sub("FLAG", struct.pack("<I", 0x08)),
            sub("NPDT", bytes(40) + struct.pack("<i", 0) + bytes(52)),
        ),
        # 0x40: it walks. NPDT: a type and a level, eight attributes (Speed 49:
        # 5 + 0.49 x 295, 149.55 units a second), then health.
        named(
            "CREA",
            "test_walker",
            sub("MODL", zstring("r\\test_walker.nif")),
            sub("FLAG", struct.pack("<I", 0x48)),
            sub("NPDT", struct.pack("<24i", 0, 1, *[50] * 4, 49, *[50] * 3, 50, *[0] * 13)),
            wanders(3000),
        ),
        # as the game's skeletons: bipedal (0x01), and nothing about walking
        named(
            "CREA",
            "test_skeleton",
            sub("MODL", zstring("r\\test_walker.nif")),
            sub("FLAG", struct.pack("<I", 0x09)),
            sub("NPDT", struct.pack("<24i", 0, 1, *[50] * 4, 49, *[50] * 3, 50, *[0] * 13)),
            wanders(3000),
        ),
        # Pool Room's (the docstring): 0x10 swims, 0x20 flies; Speed 40
        *[
            named(
                "CREA",
                obj,
                sub("MODL", zstring("r\\test_walker.nif")),
                sub("FLAG", struct.pack("<I", 0x08 | does)),
                sub("NPDT", struct.pack("<24i", 0, 1, *[50] * 4, 40, *[50] * 3, 50, *[0] * 13)),
                wanders(600),
            )
            for obj, does in (("test_fish", 0x10), ("test_bird", 0x20))
        ],
        # BYDT: the part (0 head, 3 chest), vampire, flags, type (0 skin)
        named(
            "BODY",
            "test_head",
            sub("MODL", zstring("b\\test_head.nif")),
            sub("FNAM", zstring("Test Race")),
            sub("BYDT", bytes([0, 0, 0, 0])),
        ),
        named(
            "BODY",
            "test_chest",
            sub("MODL", zstring("b\\test_chest.nif")),
            sub("FNAM", zstring("Test Race")),
            sub("BYDT", bytes([3, 0, 0, 0])),
        ),
        npc_record("test_npc", 50),
        npc_record("test_npc_dead", 0),
        npc_record("test_npc_walker", 50, wanders(3000)),
        npc_record("test_npc_stander", 50, wanders(0, 100)),
        npc_record("test_npc_diver", 50, wanders(600)),
        npc_record("test_npc_traveller", 50, travels(-800, 800, 0), travels(-800, -800, 0)),
        npc_record("test_npc_doorman", 50, travels(700, 600, 0), travels(700, -600, 0)),
        npc_record("test_npc_host", 50, *says_hello(30), wanders(0)),
        npc_record(
            "test_npc_passer",
            50,
            *says_hello(30),
            travels(800, -600, 0),
            travels(-800, -600, 0),
        ),
        npc_record("test_npc_mute", 50, *says_hello(30, "Mute"), wanders(0)),
        named("DIAL", "Hello", sub("DATA", b"\1")),
        HELLO_LINE,
        *TALKS,
        named("CLAS", "Talker", sub("FNAM", zstring("Storyteller"))),
        named(
            "FACT",
            "Test Guild",
            sub("FNAM", zstring("Guild of Tests")),
            sub("RNAM", zstring("Listener")),
            sub("RNAM", zstring("Keeper")),
            sub("FADT", bytes(240)),
        ),
        npc_record(
            SERA,
            50,
            sub("FNAM", zstring("Old Sera")),
            sub("CNAM", zstring("Talker")),
            sub("ANAM", zstring("Test Guild")),
            wanders(0),
            *has(("test_gem", 1)),
            liking=45,
            rank=1,
        ),
        npc_record(
            NOB,
            50,
            sub("FNAM", zstring("Gruff Nob")),
            wanders(0),
            sub("SCRI", zstring("NobScript")),
        ),
        npc_record("test_npc_joe", 50, sub("FNAM", zstring("Silent Joe")), wanders(0)),
        named(
            "CREA",
            PARROT,
            sub("MODL", zstring("r\\test_walker.nif")),
            sub("FNAM", zstring("Parrot")),
            sub("FLAG", struct.pack("<I", 0x48)),
            sub("NPDT", struct.pack("<24i", 0, 1, *[50] * 8, 50, *[0] * 13)),
        ),
        named(
            "CLOT",
            "test_shirt",
            sub("FNAM", zstring("Old Shirt")),
            sub("CTDT", struct.pack("<ifHH", 2, 2.0, 5, 0)),
        ),
        named(
            "CLOT",
            "test_ring",
            sub("FNAM", zstring("Silver Ring")),
            sub("CTDT", struct.pack("<ifHH", 8, 0.5, 30, 0)),
        ),
        *[
            named(
                "MISC",
                coin,
                sub("FNAM", zstring("Gold")),
                sub("MCDT", struct.pack("<fii", 0.0, value, 0)),
            )
            for coin, value in (("Gold_001", 1), ("Gold_005", 5))
        ],
        named(
            "MISC",
            "test_token",
            sub("FNAM", zstring("Token")),
            sub("MCDT", struct.pack("<fii", 1.0, 0, 0)),
            sub("SCRI", zstring("TokenScript")),
        ),
        named(
            "MISC",
            "test_gem",
            sub("FNAM", zstring("Gem")),
            sub("MCDT", struct.pack("<fii", 0.5, 90, 0)),
        ),
        levelled("test_loot", [("test_gem", 1), ("test_token", 1)], flags=1),
        npc_record(
            TRADER,
            50,
            sub("FNAM", zstring("Bett")),
            wanders(0),
            sub("SCRI", zstring("TraderScript")),
            *has(("test_ring", -5)),
        ),
        npc_record("test_npc_twin", 50, wanders(0), *has(("gold_001", 2), ("test_loot", 1))),
        named(
            "CONT",
            "test_chest",
            sub("MODL", zstring("t\\door.nif")),
            sub("FNAM", zstring("Chest")),
            *has(("gold_001", 25), ("test_loot", 3)),
        ),
        npc_record("test_npc_follower", 50, follows("player")),
        npc_record("test_npc_second", 50, follows("player")),
        npc_record("test_npc_guide", 50, follows("player", "AI_E", (-300, 800, 0))),
        npc_record("test_npc_orderly", 50, wanders(0), sub("SCRI", zstring("OrderlyScript"))),
        npc_record("test_npc_friend", 50, follows("player"), sub("SCRI", zstring("FriendScript"))),
        npc_record("test_npc_pal", 50, follows("test_npc_friend")),
        npc_record("test_npc_late", 50, follows("player")),
        npc_record("test_npc_shy", 50, follows("player"), sub("SCRI", zstring("ShyScript"))),
        npc_record(EDGE, 50, wanders(0)),
        npc_record("test_npc_nowhere", 50, sub("SCRI", zstring("NobScript"))),  # isn't anywhere
        door_record("door_in", "t\\door.nif", "Front Door"),
        door_record("door_out", "t\\door.nif", "Way Out"),
        door_record("door_locked", "t\\door.nif", "Locked Door"),
        door_record("door_nowhere", "t\\door.nif", "Door to Nowhere"),
        door_record("door_swing", "t\\slab.nif", "Swinging Door"),
        door_record("door_errand", "t\\slab.nif", "Errand Door"),
        named("STAT", "wall_left", sub("MODL", zstring("t\\wall_left.nif"))),
        named("STAT", "wall_right", sub("MODL", zstring("t\\wall_right.nif"))),
        door_record("door_nc", "t\\nc_door.nif", "No Collision Door"),
        door_record("door_dense", "t\\door.nif", "Dense Door"),
        door_record("door_border", "t\\door.nif", "Border Door"),
        interior_with_light(
            "Test Room",
            0x00404040,
            0x00FFFFFF,
            placed(100, "test_floor"),
            door_to("door_out", 101, (0.0, 150.0, 0.0), None, out_dest, math.pi),
            door_to("door_locked", 102, (150.0, 0.0, 0.0), None, out_dest, 0.0, lock=50),
            door_to("door_nowhere", 103, (-150.0, 0.0, 0.0), "Test", (0.0, 0.0, 0.0), 0.0),
            door_to(
                "door_nowhere",
                104,
                (0.0, -150.0, 0.0),
                None,
                (30 * 8192.0 + 100, 30 * 8192.0 + 100, 0.0),
                0.0,
            ),
            placed(105, "door_swing", (70.0, 100.0, 0.0)),
            door_to("door_nc", 106, (-110.0, 110.0, 0.0), None, out_dest, 0.0),
            placed(107, "test_box", (0.0, 0.0, 400.0), rot=(0.0, 0.0, 0.5)),
            placed(108, "test_target", (300.0, 300.0, 800.0), rot=(0.0, 0.0, 0.25)),
            placed(109, "test_bad", (-300.0, 300.0, 600.0)),
            placed(110, "test_missing", (300.0, -300.0, 600.0)),
            placed(111, "test_mover", (-300.0, -300.0, 600.0)),
            placed(112, "test_painting", (900.0, -900.0, 1200.0)),  # out of everyone's way
        ),
        named("STAT", "basement", sub("MODL", zstring("t\\floor.nif"))),
        *[
            named("STAT", stem, sub("MODL", zstring(f"t\\{stem}.nif")))
            for stem in ("step30", "step50", "ramp30", "ramp60")
        ],
        interior_with_light(
            "Step Room",
            0x00404040,
            0x00FFFFFF,
            placed(400, "test_floor"),  # the first static: where coc puts you
            placed(401, "step30"),
            placed(402, "step50"),
            placed(403, "ramp30"),
            placed(404, "ramp60"),
            placed(405, "test_painting", (900.0, -900.0, 1200.0)),
            placed(406, "far_crate", (-900.0, 900.0, 1200.0)),  # FarCheck's
            placed(407, "test_banner", (0.0, 250.0, 450.0)),  # high, out of the tests' way
            placed(408, "test_banner_anim", (-220.0, 250.0, 450.0)),  # left of it, swinging
            placed(409, "test_slider", (220.0, 250.0, 380.0)),  # right of it, sliding
        ),
        interior_with_light(
            "Creature Room",
            0x00404040,
            0x00FFFFFF,
            placed(450, "test_floor"),  # the first static: where coc puts you
            placed(451, "test_beast", (-150.0, 700.0, 300.0)),
            placed(452, "test_biped", (150.0, 700.0, 250.0)),
            placed(453, "test_flier", (450.0, 900.0, 200.0)),
            placed(454, "test_beast_dead", (-500.0, 900.0, 100.0)),
        ),
        named("STAT", "test_pile", sub("MODL", zstring("t\\pile.nif"))),
        interior_with_light(
            "Pile Room",
            0x00404040,
            0x00FFFFFF,
            placed(490, "test_pile"),  # the first static: where coc puts you
            placed(491, "test_floor"),
            placed(492, "test_beast", (-150.0, 700.0, 300.0), scale=0.0),
            placed(493, "test_beast_dead", (150.0, 700.0, 300.0), scale=-1.0),
        ),
        interior_with_light(
            "NPC Room",
            0x00404040,
            0x00FFFFFF,
            placed(470, "test_floor"),  # the first static: where coc puts you
            placed(471, "test_npc", (0.0, 400.0, 300.0), rot=(0.0, 0.0, math.pi)),
            placed(472, "test_npc_dead", (300.0, 400.0, 0.0)),
        ),
        interior_with_light(
            "Walk Room",
            0x00404040,
            0x00FFFFFF,
            placed(480, "test_floor"),  # the first static: where coc puts you
            placed(481, "test_walker", (300.0, 300.0, 50.0)),
            placed(482, "test_npc_walker", (-800.0, 300.0, 50.0)),
            placed(483, "test_npc_stander", (0.0, 800.0, 50.0), rot=(0.0, 0.0, math.pi)),
            placed(484, "test_skeleton", (-300.0, -500.0, 50.0)),
        ),
        path_grid(
            "Walk Room",
            [
                *((300, 300, 0), (800, 300, 0), (800, 800, 0)),
                *((-800, 300, 0), (-800, 800, 0)),
                *((-300, -500, 0), (300, -500, 0)),
            ],
            [[1], [0, 2], [1], [4], [3], [6], [5]],
        ),
        interior_with_light(
            "Errand Room",
            0x00404040,
            0x00FFFFFF,
            placed(510, "test_floor"),  # the first static: where coc puts you
            placed(511, "wall_left"),
            placed(512, "wall_right"),
            placed(513, "door_errand", (647.0, 0.0, 0.0), scale=1.55),
            placed(514, "test_npc_traveller", (-800.0, 0.0, 0.0)),
            placed(515, "test_npc_doorman", (700.0, -600.0, 0.0)),
            placed(516, "test_npc_follower", (0.0, 250.0, 0.0), rot=(0.0, 0.0, math.pi)),
            placed(517, "test_npc_second", (150.0, 400.0, 0.0), rot=(0.0, 0.0, math.pi)),
            placed(518, "test_npc_guide", (-300.0, -500.0, 0.0)),
            placed(519, "test_npc_orderly", (450.0, 300.0, 0.0)),
        ),
        path_grid(
            "Errand Room",
            [
                *((-800, 800, 0), (-800, 0, 0), (-800, -800, 0)),
                *((700, -600, 0), (700, -150, 0), (700, 150, 0), (700, 600, 0)),
                *((-300, -600, 0), (-300, 0, 0), (-300, 800, 0)),
                *((200, -600, 0), (200, 0, 0), (200, 800, 0)),
            ],
            [
                [1],
                [0, 2],
                [1],
                [4],
                [3, 5],
                [4, 6],
                [5],
                [8],
                [7, 9, 11],
                [8],
                [11],
                [10, 12, 8],
                [11],
            ],
        ),
        interior_with_light(
            "Hello Room",
            0x00404040,
            0x00FFFFFF,
            placed(550, "test_floor"),  # the first static: where coc puts you
            placed(551, "test_npc_host", (0.0, 500.0, 0.0)),
            placed(552, "test_npc_passer", (-800.0, -600.0, 0.0)),
            placed(553, "test_npc_mute", (-700.0, 500.0, 0.0)),
        ),
        interior_with_light(
            "Talk Room",
            0x00404040,
            0x00FFFFFF,
            placed(560, "test_floor"),  # the first static: where coc puts you
            placed(561, SERA, (0.0, 150.0, 0.0), rot=(0.0, 0.0, math.pi)),
            placed(562, NOB, (150.0, 0.0, 0.0), rot=(0.0, 0.0, 1.5 * math.pi)),
            placed(563, "test_npc_joe", (-150.0, 0.0, 0.0), rot=(0.0, 0.0, 0.5 * math.pi)),
            placed(564, PARROT, (0.0, -150.0, 0.0)),
        ),
        interior_with_light(
            "Shop Room",
            0x00404040,
            0x00FFFFFF,
            placed(580, "test_floor"),  # the first static: where coc puts you
            placed(581, TRADER, (0.0, 150.0, 0.0), rot=(0.0, 0.0, math.pi)),
            placed(582, "test_npc_twin", (-400.0, 400.0, 0.0)),
            placed(583, "test_npc_twin", (400.0, 400.0, 0.0)),
            placed(584, "test_chest", (0.0, -150.0, 0.0)),
        ),
        # DATA's 0x80: it behaves like an exterior
        named(
            "CELL",
            "Square",
            sub("DATA", struct.pack("<Iii", 0x81, 0, 0)),
            sub("AMBI", struct.pack("<IIIf", 0x00404040, 0x00FFFFFF, 0x00102030, 0.5)),
            *placed(570, "test_floor"),  # the first static: where coc puts you
            *placed(571, PARROT, (0.0, 150.0, 0.0), rot=(0.0, 0.0, math.pi)),
        ),
        interior_with_light(
            "Company Room",
            0x00404040,
            0x00FFFFFF,
            placed(530, "test_floor"),  # the first static: where coc puts you
            door_to("door_out", 531, (0.0, 150.0, 0.0), None, (ROW_X, ROW_Y, 0.0), 0.0),
            placed(532, "test_npc_friend", (0.0, 350.0, 0.0), rot=(0.0, 0.0, math.pi)),
            placed(533, "test_npc_pal", (200.0, 450.0, 0.0), rot=(0.0, 0.0, math.pi)),
            placed(534, "test_npc_late", (0.0, -900.0, 0.0)),
        ),
        # DATA's 0x02: it has water, at WHGT's height
        named(
            "CELL",
            "Pool Room",
            sub("DATA", struct.pack("<Iii", 0x03, 0, 0)),
            sub("WHGT", struct.pack("<f", 800.0)),
            sub("AMBI", struct.pack("<IIIf", 0x00404040, 0x00FFFFFF, 0x00102030, 0.5)),
            *placed(495, "test_floor"),  # the first static: where coc puts you
            *placed(496, "test_fish", (0.0, 500.0, 300.0)),
            *placed(497, "test_bird", (0.0, -400.0, 2000.0)),
            *placed(498, "test_npc_diver", (500.0, -300.0, 0.0)),
            *placed(499, "test_beast_dead", (-500.0, -300.0, 100.0)),
        ),
        interior_with_light(
            "Dense Room",
            0x00404040,
            0x00FFFFFF,
            placed(199, "basement", (0.0, 0.0, -600.0)),
            placed(200, "dense_floor"),
            door_to("door_out", 201, (0.0, 300.0, 0.0), None, out_dest, 0.0),
            # South, 160 from where you arrive: out to 3 units inside -1, -9's
            # west border, 30 below its land, facing west (the eye over -2, -9).
            door_to(
                "door_border",
                202,
                (100.0, -60.0, 0.0),
                None,
                (-8189.0, Y0, -30.0),
                1.5 * math.pi,
            ),
        ),
        # in a region: GetPCCell there compares with its name (console.txt)
        named("REGN", "test_region", sub("FNAM", zstring("Test Region"))),
        exterior(
            -2,
            -9,
            [sub("RGNN", zstring("test_region"))],
            door_to("door_in", 300, (X0, Y0 + 150.0, 0.0), "Test Room", (0.0, 0.0, 0.0), 0.0),
            door_to(
                "door_dense",
                301,
                (X0 + 150.0, Y0 - 300.0, 0.0),
                "Dense Room",
                (100.0, 100.0, 50.0),
                0.0,
            ),
            # east of where coe puts you, high up: an animated banner and a
            # sliding box, and the same two in the next cell east, so the
            # cells' drawing switches between the two models
            # (tests/game/anim.txt: each is still posed once a frame)
            placed(302, "test_banner_anim", (X0 + 600.0, Y0 + 150.0, 450.0)),
            placed(303, "test_slider", (X0 + 600.0, Y0 - 150.0, 300.0)),
        ),
    ]
    records.append(ltex("test", 0, "tx_test.dds"))
    for cy in range(-10, -7):
        for cx in range(-3, 0):
            records.append(land(cx, cy, vtex=[1] * 256))
            if (cx, cy) == (-1, -9):  # in the region (GetPCCell, console.txt)
                far = [
                    placed(310, "test_banner_anim", (-8192.0 + 400.0, Y0 + 400.0, 700.0)),
                    placed(311, "test_slider", (-8192.0 + 400.0, Y0 - 400.0, 600.0)),
                ]
                records.append(exterior(cx, cy, [sub("RGNN", zstring("test_region"))], *far))
            elif (cx, cy) != (-2, -9):
                records.append(exterior(cx, cy))
    # The door is 32 or more behind the ridge along the view: nearer, a door
    # set back in its frame still counts as faced (scene/facing.c).
    # The square north-east of the middle of 4, -9: two corners raised, 6
    # steps of 8 (VHGT: each vertex's change from the one before it).
    heights = [0] * (65 * 65)
    for x, y in ((33, 32), (32, 33)):
        heights[y * 65 + x], heights[y * 65 + x + 1] = 6, -6
    records.append(land(4, -9, deltas=heights, vtex=[1] * 256))
    # The row of cells Company Room's door leads to (the docstring).
    company = [
        door_to("door_in", 540, (ROW_X, ROW_Y + 150.0, 0.0), "Company Room", (0, 0, 0), 0.0),
        placed(541, "test_npc_shy", (21 * 8192.0 - 300.0, ROW_Y, 0.0)),
    ]
    rows = {
        20: [[sub("RGNN", zstring("test_region"))], *company],
        21: [placed(542, EDGE, (21 * 8192.0 + 100.0, ROW_Y + 2000.0, 0.0))],
    }
    for cx in range(20, 25):
        records.append(land(cx, 20, vtex=[1] * 256))
        records.append(exterior(cx, 20, *rows.get(cx, [])))
    ridge_x, ridge_y = 4.5 * 8192.0, -8.5 * 8192.0
    records.append(
        exterior(
            4,
            -9,
            door_to(
                "door_in",
                320,
                (ridge_x + 88.0, ridge_y + 88.0, 0.0),
                "Test Room",
                (0.0, 0.0, 0.0),
                0.0,
                rot_z=math.pi / 4,
            ),
        )
    )
    write_content_file(out / "Morrowind.esm", Header(), records)
    # The game's font, named by Morrowind.ini as the game's names its own.
    (out / "Fonts").mkdir(exist_ok=True)
    fnt, tex = test_font()
    (out / "Fonts" / "test_font.fnt").write_bytes(fnt)
    (out / "Fonts" / "test_font.tex").write_bytes(tex)
    # And a text colour of its own, written loosely (OpenMW drops the spaces).
    (out.parent / "Morrowind.ini").write_text(
        "[Fonts]\r\nFont 0=test_font\r\n[FontColor]\r\ncolor_normal_pressed=250, 240 ,2 30\r\n",
        encoding="cp1252",
    )
    # The loading screen's splash picture: a colour in each quarter.
    (out / "Splash").mkdir(exist_ok=True)
    (out / "Splash" / "Splash_Test.tga").write_bytes(splash_picture())
    (out.parent / "oldsave.gws").write_bytes(old_save())
    print(f"wrote a test game to {out}")


if __name__ == "__main__":
    main(Path(sys.argv[1]))

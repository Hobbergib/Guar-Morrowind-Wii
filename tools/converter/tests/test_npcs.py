"""Tests for NPCs' looks (npcs.py), their models (attach.py) and their
placing (cells.py), checked against OpenMW's NpcAnimation (updateNpcBase,
updateParts, addPartGroup, getBodyParts, getVampireHead), attach.cpp,
InventoryStore::autoEquipArmor, autoCalculateSkills, getLevelledItem,
ContainerStore::fill and Npc::adjustScale."""

import random
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import actorstats  # noqa: E402
import attach  # noqa: E402
import cells  # noqa: E402
import npcs  # noqa: E402
from esm import FLAG_PERSISTENT, zstring  # noqa: E402
from mesh import build_model, flatten_model, read_gmd, write_gmd  # noqa: E402
from nif import read_nif  # noqa: E402
from test_actors import Files, boxed, world  # noqa: E402
from test_cells import interior_with_light, placed  # noqa: E402
from test_loadorder import named, sub  # noqa: E402
from test_nif import (  # noqa: E402
    QUAD,
    av_object,
    f32,
    i32,
    links,
    nif,
    node,
    shape,
    tri_shape_data,
    u32,
)
from test_skin import bone_node, posed_positions, skin_bone  # noqa: E402

N = npcs


def race(name, beast=False, bonuses=(), height=(1.0, 1.0), weight=(1.0, 1.0)):
    pairs = list(bonuses) + [(-1, 0)] * (7 - len(bonuses))
    radt = b"".join(struct.pack("<2i", s, b) for s, b in pairs) + bytes(64)
    radt += struct.pack("<4fi", *height, *weight, N.RACE_BEAST if beast else 0)
    return named("RACE", name, sub("RADT", radt))


def body(part_id, race_name, part, model, female=False, kind=N.BODY_SKIN, vampire=False, flags=0):
    bydt = bytes([part, int(vampire), flags | (N.BODY_FEMALE if female else 0), kind])
    return named(
        "BODY",
        part_id,
        sub("MODL", zstring(model)),
        sub("FNAM", zstring(race_name)),
        sub("BYDT", bydt),
    )


def parts(*refs):
    """INDX, then BNAM and CNAM, for each (PRT, male, female)."""
    out = []
    for prt, male, female in refs:
        out.append(sub("INDX", bytes([prt])))
        if male:
            out.append(sub("BNAM", zstring(male)))
        if female:
            out.append(sub("CNAM", zstring(female)))
    return out


def armor(item_id, kind, rating, weight=1.0, value=10, health=100, refs=()):
    aodt = struct.pack("<ifiiii", kind, weight, value, health, 0, rating)
    return named("ARMO", item_id, sub("AODT", aodt), *parts(*refs))


def clothing(item_id, kind, value=10, refs=()):
    return named(
        "CLOT", item_id, sub("CTDT", struct.pack("<ifHH", kind, 1.0, value, 0)), *parts(*refs)
    )


def levelled(list_id, items, chance=0, flags=0):
    subs = [sub("DATA", struct.pack("<i", flags)), sub("NNAM", bytes([chance]))]
    subs.append(sub("INDX", struct.pack("<i", len(items))))
    for item, level in items:
        subs += [sub("INAM", zstring(item)), sub("INTV", struct.pack("<H", level))]
    return named("LEVI", list_id, *subs)


def stats(skills=None, level=1, health=50):
    """A 52-byte NPDT: the record's own skills."""
    values = [0] * 27
    for s, v in (skills or {}).items():
        values[s] = v
    return sub("NPDT", struct.pack("<h8B27BxHHH4xi", level, *[40] * 8, *values, health, 0, 0, 0))


def npc(
    npc_id,
    race_name="Dark Elf",
    female=False,
    items=(),
    head="",
    hair="",
    npdt=None,
    extra=(),
    persistent=False,
):
    subs = [sub("RNAM", zstring(race_name)), sub("CNAM", zstring("Guard"))]
    subs.append(sub("FLAG", struct.pack("<i", N.NPC_FEMALE if female else 0)))
    if head:
        subs.append(sub("BNAM", zstring(head)))
    if hair:
        subs.append(sub("KNAM", zstring(hair)))
    subs.append(npdt if npdt is not None else stats())
    for item, count in items:
        subs.append(sub("NPCO", struct.pack("<i", count) + item.encode().ljust(32, b"\0")))
    flags = FLAG_PERSISTENT if persistent else 0
    return named("NPC_", npc_id, *subs, *extra, flags=flags)


SKIN = [
    body("de_m_chest", "Dark Elf", 3, "b\\de_m_skins.nif"),
    body("de_m_groin", "Dark Elf", 4, "b\\de_m_skins.nif"),
    body("de_m_hand", "Dark Elf", 5, "b\\de_m_skins.nif"),
    body("de_m_foot", "Dark Elf", 9, "b\\de_m_foot.nif"),
    body("de_m_upperleg", "Dark Elf", 12, "b\\de_m_skins.nif"),
    body("de_m_head", "Dark Elf", 0, "b\\de_m_head.nif"),
    body("de_m_hair", "Dark Elf", 1, "b\\de_m_hair.nif"),
]
NO_FILES = Files({})


def looked(records, npc_id, vfs=NO_FILES):
    return N.Npcs(world(race("Dark Elf"), *SKIN, *records), vfs).by_id[npc_id]


def models(look):
    return {p.prt: p.model for p in look.parts}


class RaceSkinTest(unittest.TestCase):
    def test_a_womans_parts_fall_back_on_a_mans(self):
        parts_ = {
            p.id: p
            for p in [
                N.BodyPart("m_chest", 3, False, 0, 0, "de", "m_chest.nif"),
                N.BodyPart("f_chest", 3, False, N.BODY_FEMALE, 0, "de", "f_chest.nif"),
                N.BodyPart("m_hand", 5, False, 0, 0, "de", "m_hand.nif"),
                N.BodyPart("z_m_hand.1st", 5, False, 0, 0, "de", "1st.nif"),  # first person
                N.BodyPart("x_hand", 5, False, N.BODY_NOT_PLAYABLE, 0, "de", "np.nif"),
                N.BodyPart("o_hand", 5, False, 0, 0, "other", "other.nif"),
                N.BodyPart("c_hand", 5, False, 0, 1, "de", "clothing.nif"),
            ]
        }
        female = N.race_skin(parts_, "DE", True)
        self.assertEqual(female[N.PRT_CUIRASS].model, "f_chest.nif")
        # both hands from the man's one hand part
        self.assertEqual(female[N.PRT_RHAND].model, "m_hand.nif")
        self.assertEqual(female[N.PRT_LHAND].model, "m_hand.nif")
        male = N.race_skin(parts_, "de", False)
        self.assertEqual(male[N.PRT_CUIRASS].model, "m_chest.nif")
        self.assertIsNone(male[N.PRT_NECK])

    def test_vampire_head(self):
        parts_ = {
            "v": N.BodyPart("v", 0, True, 0, 0, "de", "vamp.nif"),
            "vf": N.BodyPart("vf", 0, True, N.BODY_FEMALE, 0, "de", "vampf.nif"),
        }
        self.assertEqual(N.vampire_head(parts_, "De", False).model, "vamp.nif")
        self.assertEqual(N.vampire_head(parts_, "De", True).model, "vampf.nif")
        self.assertIsNone(N.vampire_head(parts_, "other", True))


class LevelledTest(unittest.TestCase):
    def test_chance_none_and_level(self):
        w = world(
            levelled("never", [("a", 1)], chance=100),
            levelled("low", [("a", 1), ("b", 1), ("c", 5)]),
            levelled("all", [("a", 1), ("c", 5)], flags=actorstats.ITEM_LEVELLED_ALL),
            levelled("outer", [("low", 1)]),
        )
        rng = random.Random(1)
        self.assertEqual(actorstats.levelled(w, w.get("LEVI", "never"), rng), "")
        # at level 1: only the highest level reached (1), never the level-5 item
        picks = {actorstats.levelled(w, w.get("LEVI", "low"), rng) for _ in range(50)}
        self.assertEqual(picks, {"a", "b"})
        picks = {actorstats.levelled(w, w.get("LEVI", "all"), rng, level=5) for _ in range(50)}
        self.assertEqual(picks, {"a", "c"})
        picks = {actorstats.levelled(w, w.get("LEVI", "low"), rng, level=5) for _ in range(20)}
        self.assertEqual(picks, {"c"})
        # a list in a list
        self.assertIn(actorstats.levelled(w, w.get("LEVI", "outer"), rng), {"a", "b"})

    def test_each_item_of_a_count_picks_again(self):
        w = world(
            levelled("each", [("a", 1), ("b", 1), ("c", 1)], flags=actorstats.ITEM_LEVELLED_EACH),
            levelled("once", [("x", 1), ("y", 1), ("z", 1)]),
            npc("n", items=[("each", 30), ("once", 30), ("plain", 1), ("plain", 2)]),
        )
        items = actorstats.inventory(w, w.get("NPC_", "n"), random.Random(5))
        self.assertEqual(set(items[:3]), {"a", "b", "c"})
        self.assertEqual(len(items), 5)  # three from "each", one from "once", "plain" once
        self.assertIn(items[3], {"x", "y", "z"})
        self.assertEqual(items[4], "plain")
        # the same seed, the same items
        self.assertEqual(items, actorstats.inventory(w, w.get("NPC_", "n"), random.Random(5)))


class SkillsTest(unittest.TestCase):
    def test_autocalculated(self):
        # combat class: heavy armor major, unarmored minor; the race +5 heavy armor
        cldt = struct.pack("<2ii", 0, 0, 0) + struct.pack(
            "<2i", N.SKILL_UNARMORED, N.SKILL_HEAVY_ARMOR
        )
        cldt += struct.pack("<8i", *[-1] * 8) + struct.pack("<2i", 0, 0)
        w = world(
            race("Dark Elf", bonuses=[(N.SKILL_HEAVY_ARMOR, 5)]),
            named("CLAS", "Guard", sub("CLDT", cldt)),
            npc("n", npdt=sub("NPDT", struct.pack("<h6xi", 5, 0))),
        )
        skills = actorstats.npc_skills(w, w.get("NPC_", "n"))
        self.assertEqual(skills[N.SKILL_HEAVY_ARMOR], 25 + 5 + 5 + 5 + 4 * 1.5)  # 46
        self.assertEqual(skills[N.SKILL_UNARMORED], 10 + 5 + 4 * 1.0)  # magic: no bonus
        self.assertEqual(skills[N.SKILL_LIGHT_ARMOR], 5)  # 5.4
        self.assertEqual(skills[N.SKILL_MEDIUM_ARMOR], 12)  # 5 + 5 + 4 x 0.6

    def test_a_records_own(self):
        w = world(race("Dark Elf"), npc("n", npdt=stats({N.SKILL_UNARMORED: 33})))
        self.assertEqual(actorstats.npc_skills(w, w.get("NPC_", "n"))[N.SKILL_UNARMORED], 33)


CUIRASS_PART = ((N.PRT_CUIRASS, "a_chest", ""),)


class EquipTest(unittest.TestCase):
    def slots(self, items, skills, *records, race_name="Dark Elf"):
        w = world(
            race("Dark Elf"),
            race("Khajiit", beast=True),
            *records,
            npc("n", race_name=race_name, items=[(i, 1) for i in items], npdt=stats(skills)),
        )
        people = N.Npcs(w, NO_FILES)
        n = w.get("NPC_", "n")
        return people.equip("n", n, race_name, race_name == "Khajiit")

    def test_armor_no_better_than_unarmored_is_left_off(self):
        # unarmored 30: (0.1 x 30) x (0.065 x 30) = 5.85; heavy armor at 30 counts in full
        skills = {N.SKILL_UNARMORED: 30, N.SKILL_HEAVY_ARMOR: 30}
        records = [armor("weak", 1, 5, weight=40), armor("strong", 1, 6, weight=40)]
        self.assertNotIn(N.SLOT_CUIRASS, self.slots(["weak"], skills, *records))
        self.assertEqual(
            self.slots(["weak", "strong"], skills, *records)[N.SLOT_CUIRASS].id, "strong"
        )

    def test_the_better_rating_by_its_weight_class(self):
        # a medium cuirass (20, under 30 x 0.9) at medium 60: 10 x 60 / 30 = 20 beats 15
        skills = {N.SKILL_HEAVY_ARMOR: 30, N.SKILL_MEDIUM_ARMOR: 60}
        records = [armor("heavy", 1, 15, weight=40), armor("medium", 1, 10, weight=20)]
        for order in (["heavy", "medium"], ["medium", "heavy"]):
            self.assertEqual(self.slots(order, skills, *records)[N.SLOT_CUIRASS].id, "medium")

    def test_broken_armor_and_clothing_under_armor(self):
        skills = {N.SKILL_HEAVY_ARMOR: 30}
        records = [
            armor("broken", 5, 50, weight=40, health=0),
            armor("boots", 5, 10, weight=40),
            clothing("shoes", 1, value=1000),
        ]
        slots = self.slots(["shoes", "broken", "boots"], skills, *records)
        self.assertEqual(slots[N.SLOT_BOOTS].id, "boots")  # armor first; shoes don't replace it

    def test_clothing_by_value_and_rings(self):
        records = [
            clothing("cheap", 2, 5),
            clothing("dear", 2, 50),
            clothing("r10", 8, 10),
            clothing("r20", 8, 20),
            clothing("r30", 8, 30),
        ]
        slots = self.slots(["cheap", "dear", "r10", "r20", "r30"], {}, *records)
        self.assertEqual(slots[N.SLOT_SHIRT].id, "dear")
        self.assertEqual(slots[N.SLOT_LRING].id, "r30")
        self.assertEqual(slots[N.SLOT_RRING].id, "r20")

    def test_beasts_wear_no_boots_or_full_helms(self):
        records = [
            clothing("shoes", 1, refs=((N.PRT_RFOOT, "shoe", ""),)),
            armor("helm", 0, 50, weight=0, refs=((N.PRT_HEAD, "helm", ""),)),
        ]
        self.assertEqual(self.slots(["shoes", "helm"], {}, *records, race_name="Khajiit"), {})
        self.assertEqual(len(self.slots(["shoes", "helm"], {}, *records)), 2)


class DressTest(unittest.TestCase):
    def test_skin_head_and_hair(self):
        look = looked([npc("n", head="de_m_head", hair="de_m_hair")], "n").look
        m = models(look)
        self.assertEqual(m[N.PRT_HEAD], "meshes\\b\\de_m_head.nif")
        self.assertEqual(m[N.PRT_HAIR], "meshes\\b\\de_m_hair.nif")
        self.assertEqual(m[N.PRT_RHAND], m[N.PRT_LHAND])
        self.assertEqual(m[N.PRT_CUIRASS], "meshes\\b\\de_m_skins.nif")
        hair = next(p for p in look.parts if p.prt == N.PRT_HAIR)
        self.assertEqual((hair.bone, hair.filter), ("Head", "hair"))
        hand = next(p for p in look.parts if p.prt == N.PRT_LHAND)
        self.assertEqual((hand.bone, hand.filter), ("Left Hand", "Left Hand"))

    def test_a_robe_covers_and_armor_beats_clothing(self):
        records = [
            body("robe_chest", "", 3, "c\\robe.nif", kind=1),
            body("shirt_chest", "", 3, "c\\shirt.nif", kind=1),
            body("shirt_hand", "", 5, "c\\shirt_hand.nif", kind=1),
            body("greaves_foot", "", 9, "a\\greaves.nif", kind=2),
            body("helm_head", "", 0, "a\\helm.nif", kind=2),
            clothing("robe", 4, refs=((N.PRT_CUIRASS, "robe_chest", ""),)),
            clothing(
                "shirt",
                2,
                refs=((N.PRT_CUIRASS, "shirt_chest", ""), (N.PRT_RHAND, "shirt_hand", "")),
            ),
            clothing("shoes", 1, refs=((N.PRT_RFOOT, "missing", ""),)),
            armor("greaves", 4, 50, weight=0, refs=((N.PRT_RFOOT, "greaves_foot", ""),)),
            armor("helm", 0, 50, weight=0, refs=((N.PRT_HEAD, "helm_head", ""),)),
            npc(
                "n",
                head="de_m_head",
                hair="de_m_hair",
                items=[("robe", 1), ("shirt", 1), ("shoes", 1), ("greaves", 1), ("helm", 1)],
            ),
        ]
        m = models(looked(records, "n").look)
        self.assertEqual(m[N.PRT_CUIRASS], "meshes\\c\\robe.nif")  # 24 beats the shirt's 2
        self.assertNotIn(N.PRT_GROIN, m)  # the robe keeps the skin off
        self.assertNotIn(N.PRT_RLEG, m)
        self.assertEqual(m[N.PRT_RHAND], "meshes\\c\\shirt_hand.nif")
        self.assertEqual(m[N.PRT_LHAND], "meshes\\b\\de_m_skins.nif")
        # the shoes' part has no body part: the slot is kept clear, at the shoes'
        # priority; the greaves' armor (3) still beats it
        self.assertEqual(m[N.PRT_RFOOT], "meshes\\a\\greaves.nif")
        self.assertEqual(m[N.PRT_LFOOT], "meshes\\b\\de_m_foot.nif")
        # a helm over the head: no hair
        self.assertEqual(m[N.PRT_HEAD], "meshes\\a\\helm.nif")
        self.assertNotIn(N.PRT_HAIR, m)

    def test_a_womans_part_of_an_item(self):
        records = [
            body("shirt_m", "", 3, "c\\shirt_m.nif", kind=1),
            body("shirt_f", "", 3, "c\\shirt_f.nif", kind=1, female=True),
            clothing("shirt", 2, refs=((N.PRT_CUIRASS, "shirt_m", "shirt_f"),)),
            npc("him", items=[("shirt", 1)]),
            npc("her", female=True, items=[("shirt", 1)]),
        ]
        people = N.Npcs(world(race("Dark Elf"), *SKIN, *records), NO_FILES)
        self.assertEqual(models(people.by_id["him"].look)[N.PRT_CUIRASS], "meshes\\c\\shirt_m.nif")
        self.assertEqual(models(people.by_id["her"].look)[N.PRT_CUIRASS], "meshes\\c\\shirt_f.nif")

    def test_a_vampires_head(self):
        records = [
            body("vamp", "Dark Elf", 0, "b\\vamp.nif", vampire=True),
            named("SPEL", "vampire attributes", sub("ENAM", struct.pack("<h22x", N.VAMPIRISM))),
            npc(
                "n",
                head="de_m_head",
                extra=[sub("NPCS", zstring("Vampire Attributes").ljust(32, b"\0"))],
            ),
        ]
        self.assertEqual(models(looked(records, "n").look)[N.PRT_HEAD], "meshes\\b\\vamp.nif")

    def test_skeletons_and_animations(self):
        vfs = Files(
            {
                "meshes\\xbase_anim.kf": b"",
                "meshes\\xbase_anim_female.kf": b"",
                "meshes\\xbase_animkna.kf": b"",
                "meshes\\xargonian_swimkna.kf": b"",
                "meshes\\xanim_dancer.kf": b"",
            }
        )
        w = world(
            race("Dark Elf", height=(1.0, 0.9), weight=(1.1, 0.8)),
            race("Argonian", beast=True),
            npc("him"),
            npc("her", female=True),
            npc("lizard", race_name="Argonian"),
            npc("dancer", female=True, extra=[sub("MODL", zstring("anim_dancer.nif"))]),
            npc("kna", extra=[sub("MODL", zstring("base_animkna.nif"))]),
        )
        people = N.Npcs(w, vfs)
        him, her = people.by_id["him"], people.by_id["her"]
        self.assertEqual(him.look.skeleton, "meshes\\xbase_anim.nif")
        self.assertEqual(him.look.sources, ("meshes\\xbase_anim.kf",))
        self.assertEqual(him.scale, (struct.unpack("<f", struct.pack("<f", 1.1))[0], 1.0))
        self.assertEqual(her.look.skeleton, "meshes\\xbase_anim_female.nif")
        self.assertEqual(
            her.look.sources, ("meshes\\xbase_anim.kf", "meshes\\xbase_anim_female.kf")
        )
        self.assertAlmostEqual(her.scale[1], 0.9, places=6)
        lizard = people.by_id["lizard"].look
        self.assertEqual(lizard.skeleton, "meshes\\xbase_animkna.nif")
        self.assertEqual(lizard.sources[-1], "meshes\\xargonian_swimkna.kf")
        dancer = people.by_id["dancer"].look
        self.assertEqual(dancer.skeleton, "meshes\\xanim_dancer.nif")
        self.assertEqual(dancer.sources[-1], "meshes\\xanim_dancer.kf")
        # the beast skeleton named as a model isn't a custom one: a man's
        # animations only (his default skeleton's are xbase_anim's)
        kna = people.by_id["kna"].look
        self.assertEqual(kna.skeleton, "meshes\\xbase_animkna.nif")
        self.assertEqual(kna.sources, ("meshes\\xbase_anim.kf",))
        # every NPC collides as base_anim's box says, whatever its skeleton
        self.assertEqual(people.by_id["dancer"].plain, N.BASE_ANIM)
        self.assertEqual(people.by_id["lizard"].plain, N.BASE_ANIM_KNA)

    def test_a_look_names_its_model(self):
        records = [npc("a", head="de_m_head"), npc("b", head="de_m_head"), npc("c")]
        people = N.Npcs(world(race("Dark Elf"), *SKIN, *records), NO_FILES)
        a, b, c = (people.by_id[k].look.pack_name() for k in "abc")
        self.assertEqual(a, b)
        self.assertNotEqual(a, c)
        self.assertTrue(a.startswith("meshes/npcs/") and a.endswith(".gmd"))


# ---- attach.py --------------------------------------------------------------


def skeleton():
    """Root > Bip01 > Bip01 Head (z 90) > Head (z 100), with a shape of
    its own that isn't drawn; Bip01 > Left Hand (x 10)."""
    return read_nif(
        nif(
            [
                ("NiNode", node("Skel", children=[1])),
                ("NiNode", bone_node("Bip01", children=[2, 5])),
                ("NiNode", bone_node("Bip01 Head", children=[3], translation=(0, 0, 90))),
                ("NiNode", bone_node("Head", children=[4], translation=(0, 0, 10))),
                ("NiTriShape", shape("Tri Head", 6)),
                ("NiNode", bone_node("Left Hand", translation=(10, 0, 0))),
                ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2)])),
            ]
        ),
        "skel.nif",
    )


def rigid_part():
    """A hat: a BoneOffset 5 up, and a triangle."""
    return attach.part_file(
        read_nif(
            nif(
                [
                    ("NiNode", node("Hat", children=[1, 2])),
                    ("NiNode", bone_node("BoneOffset", translation=(0, 0, 5))),
                    ("NiTriShape", shape("Tri Hat", 3)),
                    ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2)])),
                ]
            ),
            "hat.nif",
        )
    )


def skinned_part():
    """Skins bound to "Bip01 Head" where the file's own bone stands far
    off (the skeleton's places them): "Tri Head 1" and "Tri Chest", and a
    shape that isn't skinned (left out of a skinned file)."""
    skin_data = f32(1, 0, 0, 0, 1, 0, 0, 0, 1) + f32(0, 0, 0) + f32(1.0) + u32(1) + i32(-1)
    skin_data += skin_bone([(v, 1.0) for v in range(4)])
    return attach.part_file(
        read_nif(
            nif(
                [
                    ("NiNode", node("Part", children=[1, 3, 5, 9])),
                    ("NiNode", bone_node("Bip01", children=[2], translation=(500, 0, 0))),
                    ("NiNode", bone_node("BIP01 HEAD")),
                    ("NiTriShape", shape("Tri Head 1", 4, skin=7)),
                    ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2)])),
                    ("NiTriShape", shape("Tri Chest", 6, skin=8)),
                    ("NiTriShapeData", tri_shape_data(QUAD, [(0, 2, 3)])),
                    ("NiSkinInstance", i32(10) + i32(0) + links(2)),
                    ("NiSkinInstance", i32(10) + i32(0) + links(2)),
                    ("NiTriShape", shape("Head extra", 11)),
                    ("NiSkinData", skin_data),
                    ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 3)])),
                ]
            ),
            "skins.nif",
        )
    )


def offset_skinned_part():
    """As the Morrowind Optimization Patch's armor: the skinned shape has a
    transform of its own (40 up), and its NiSkinData's overall transform
    takes it back (40 down), so the two cancel only with the shape's."""
    skin_data = f32(1, 0, 0, 0, 1, 0, 0, 0, 1) + f32(0, 0, -40) + f32(1.0) + u32(1) + i32(-1)
    skin_data += skin_bone([(v, 1.0) for v in range(4)])
    shape_record = av_object("Tri Head 2", translation=(0, 0, 40)) + i32(4) + i32(5)
    return attach.part_file(
        read_nif(
            nif(
                [
                    ("NiNode", node("", children=[1, 3])),
                    ("NiNode", bone_node("Bip01", children=[2])),
                    ("NiNode", bone_node("Bip01 Head")),
                    ("NiTriShape", shape_record),
                    ("NiTriShapeData", tri_shape_data(QUAD, [(0, 1, 2)])),
                    ("NiSkinInstance", i32(6) + i32(1) + links(2)),
                    ("NiSkinData", skin_data),
                ]
            ),
            "offset.nif",
        )
    )


def drawn(flat):
    """Every triangle as drawn at rest: three points each, rounded."""
    model = read_gmd(write_gmd(build_model(flat)))
    corners = posed_positions(model, model.skin)
    out = []
    for batch in model.batches:
        for t in range(0, len(batch.indices), 3):
            out.append(
                tuple(tuple(round(v, 3) for v in corners[c[1]]) for c in batch.indices[t : t + 3])
            )
    return out


def turn(t):
    """A triangle's corners from its lowest, keeping their order."""
    k = t.index(min(t))
    return t[k:] + t[:k]


class AttachTest(unittest.TestCase):
    def test_a_rigid_part_hangs_on_its_node(self):
        flat = attach.dress(skeleton(), None, [(rigid_part(), "head", "Head")])
        self.assertEqual(len(flat.shapes), 1)  # the skeleton's own shape isn't drawn
        [tri] = drawn(flat)
        self.assertEqual(turn(tri), ((0, 0, 105), (1, 0, 105), (1, 1, 105)))

    def test_on_a_left_node_its_mirrored(self):
        [tri] = drawn(attach.dress(skeleton(), None, [(rigid_part(), "Left Hand", "Left Hand")]))
        # x flipped, about the node; the corners go round the other way, so
        # the triangle still faces up
        self.assertEqual(sorted(tri), [(9, 0, 5), (9, 1, 5), (10, 0, 5)])
        a, b, c = tri
        normal_z = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
        self.assertGreater(normal_z, 0)

    def test_a_skinned_part_gives_its_filtered_skins(self):
        flat = attach.dress(skeleton(), None, [(skinned_part(), "Head", "Head")])
        self.assertEqual([s.shape.name for s in flat.shapes], ["Tri Head 1"])
        self.assertTrue(flat.skinned)
        # bound to the skeleton's Bip01 Head (z 90), not the file's own
        [tri] = drawn(flat)
        self.assertEqual(turn(tri), ((0, 0, 90), (1, 0, 90), (1, 1, 90)))
        self.assertIn("Bip01 Head", flat.bones.names)

    def test_a_skinned_shapes_own_transform_is_kept(self):
        # OpenMW's CopyRigVisitor copies the shape's node with its skin, so
        # its transform moves the skinned result (the patch's armor floated
        # without it)
        [tri] = drawn(attach.dress(skeleton(), None, [(offset_skinned_part(), "Head", "Head")]))
        self.assertEqual(turn(tri), ((0, 0, 90), (1, 0, 90), (1, 1, 90)))

    def test_a_lone_files_skinned_shape_is_drawn_through_its_node(self):
        # The model viewer's case: the skinned result is drawn under the
        # shape's own node (RigGeometry undoes only the nodes above it), so
        # the shape's 40 up and its skin's 40 down cancel
        [tri] = drawn(flatten_model(offset_skinned_part().nif))
        self.assertEqual(turn(tri), ((0, 0, 0), (1, 0, 0), (1, 1, 0)))

    def test_a_part_with_no_node_is_left_out(self):
        flat = attach.dress(skeleton(), None, [(rigid_part(), "Tail", "Tail")])
        self.assertEqual(flat.shapes, [])
        self.assertEqual(flat.skipped, {"part with no node to hang on": 1})

    def test_filters(self):
        self.assertTrue(attach.filter_matches("Tri Left Hand 2", "left hand"))
        self.assertTrue(attach.filter_matches("Hair Long", "hair"))
        self.assertFalse(attach.filter_matches("Tri Chest", "Head"))


# ---- cells.py ---------------------------------------------------------------


class PlacingTest(unittest.TestCase):
    def test_who_is_put_on_the_ground(self):
        vfs = Files({"meshes\\base_anim.nif": boxed((30, 30, 60), (0, 0, 60))})
        dead = stats(health=0)
        people = N.Npcs(
            world(
                race("Dark Elf", height=(1.0, 1.0), weight=(1.0, 1.0)),
                *(*SKIN, npc("walker"), npc("corpse", npdt=dead)),
                npc("old corpse", npdt=dead, persistent=True),
            ),
            vfs,
        )
        for who in ("walker", "corpse", "old corpse"):
            self.assertTrue(people.settles(who, -100.0, 1.0, 0.0))  # 0.9 x 120 isn't under
            self.assertTrue(people.settles(who, -500.0, 1.0, None))  # nor is there water here
        # in deep water only the long dead lie on the bottom
        self.assertFalse(people.settles("walker", -110.0, 1.0, 0.0))
        self.assertFalse(people.settles("corpse", -110.0, 1.0, 0.0))
        self.assertTrue(people.settles("old corpse", -110.0, 1.0, 0.0))

    def test_npcs_in_a_cell(self):
        vfs = Files({"meshes\\base_anim.nif": boxed((30, 30, 60), (0, 0, 60))})
        w = world(
            race("Dark Elf", height=(1.2, 1.0), weight=(0.8, 1.0)),
            *SKIN,
            npc("walker", head="de_m_head"),
            npc("corpse", npdt=stats(health=0)),
            interior_with_light(
                "Room",
                0,
                0,
                placed(1, "walker", pos=(100.0, 0.0, 0.0), rot=(0.0, 0.0, 1.0), scale=2.0),
                placed(2, "corpse"),
            ),
        )
        people = N.Npcs(w, vfs)
        name = people.by_id["walker"].look.pack_name()
        corpse_look = people.by_id["corpse"].look
        dead = corpse_look.pack_name()
        self.assertEqual(people.looks(w), {name: people.by_id["walker"].look, dead: corpse_look})
        bounds = {name: ((0.0, 0.0, 50.0), 10.0), dead: ((0.0, 0.0, 10.0), 50.0)}
        both = {name, dead}
        [room] = cells.build_cells(w, bounds, skinned=both, animated=both, npcs=people)
        [walker] = room.models[name]
        [corpse] = room.models[dead]
        self.assertEqual(room.skipped, 0)
        self.assertTrue(corpse.dead and not walker.dead)
        # race proportions: sideways 0.8, upwards 1.2, then the reference's 2
        m = walker.matrix
        self.assertAlmostEqual(sum(m[i][0] ** 2 for i in range(3)) ** 0.5, 1.6, places=5)
        self.assertAlmostEqual(sum(m[i][1] ** 2 for i in range(3)) ** 0.5, 1.6, places=5)
        self.assertAlmostEqual(m[2][2], 2.4, places=5)
        self.assertAlmostEqual(walker.center[2], 120.0, places=4)
        self.assertAlmostEqual(walker.radius, 10.0 * 2 * 1.2, places=5)
        # the box isn't the race's: base_anim's, at the reference's scale
        back = cells.read_gcl(room.data)
        box, corpse_box = back["actors"]
        self.assertTrue(corpse_box["flags"] & cells.ACTOR_DEAD)  # walked through
        self.assertFalse(box["flags"] & cells.ACTOR_DEAD)
        self.assertEqual([round(v, 3) for v in box["half"]], [60, 60, 120])
        self.assertEqual([round(v, 3) for v in box["offset"]], [0, 0, 120])
        self.assertTrue(box["flags"] & cells.ACTOR_SETTLES)
        # the reference's own scale, so moving it keeps the race's proportions
        self.assertAlmostEqual(box["scale"], 2.0, places=5)
        self.assertAlmostEqual(corpse_box["scale"], 1.0, places=5)
        # what it walks by: the race's weight counts, its height doesn't
        self.assertAlmostEqual(box["stride"], 1.6, places=5)
        self.assertEqual(
            box["flags"] & (cells.ACTOR_BIPED | cells.ACTOR_WALKS | cells.ACTOR_SWIMS),
            cells.ACTOR_BIPED | cells.ACTOR_WALKS | cells.ACTOR_SWIMS,
        )

    def test_one_a_list_of_creatures_picks(self):
        """OpenMW's CreatureLevList places whatever record the list names."""
        vfs = Files({"meshes\\base_anim.nif": boxed((30, 30, 60), (0, 0, 60))})
        picks = [sub("NNAM", b"\0"), sub("CNAM", zstring("captive")), sub("INTV", b"\1\0")]
        w = world(
            *(race("Dark Elf"), *SKIN, npc("Captive"), named("LEVC", "cattle", *picks)),
            interior_with_light("Lair", 0, 0, placed(1, "cattle", pos=(5.0, 0.0, 0.0))),
        )
        people = N.Npcs(w, vfs)
        name = people.by_id["captive"].look.pack_name()
        self.assertEqual(list(people.looks(w)), [name])  # so its model is made
        [room] = cells.build_cells(w, {name: ((0.0, 0.0, 50.0), 10.0)}, npcs=people)
        self.assertEqual(room.levelled, 1)
        back = cells.read_gcl(room.data)
        [who] = back["actors"]
        self.assertEqual(back["names"][who["ref"]][1], "Captive")
        self.assertEqual(back["refs"][who["ref"]][3], 5.0)
        self.assertTrue(who["flags"] & cells.ACTOR_NPC)


if __name__ == "__main__":
    unittest.main()

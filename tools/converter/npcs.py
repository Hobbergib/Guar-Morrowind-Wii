"""NPCs' looks, as OpenMW dresses them, for the converter to draw.

OpenMW draws an NPC (MWRender::NpcAnimation) as a skeleton with no shapes
of its own (setObjectRoot's base-only instance) and body parts attached to
its bones. This works out, from the content files, which parts each NPC
record wears; attach.py builds the model from them.

The skeleton (updateNpcBase, getActorSkeleton): base_animkna.nif for a
beast race, base_anim_female.nif for a woman, else base_anim.nif, each the
x model when its .kf exists (correctActorModelPath); a record's own model
instead when it names one. Its animations, in addAnimSource's order:
xbase_anim.kf, the skeleton's own .kf, a custom model's .kf, and
xargonian_swimkna.kf for an argonian.

The parts (updateParts): what autoEquip puts in each slot, by the slot's
priority (a robe covers the legs and chest; armor beats clothing in the
same slot), then the head and hair from the record (a vampire's head from
its race's vampire head), then the race's skin for every part still free
(getBodyParts). Equipment (InventoryStore::autoEquipArmor): armor, then
clothing, in the order the inventory was filled; armor no better than the
NPC's unarmored rating is left in the pack; a better item replaces a
worse. The skills that decide it: the record's, or worked out from the
class, race and level for an autocalculated NPC (autoCalculateSkills).

Levelled items: OpenMW picks one at random, at the player's level, when
the NPC is first loaded. Guar picks with a generator seeded by the NPC's
ID at level 1 (a new game), so every load (and every placed copy of one
NPC) wears the same: a deviation (docs/status.md). Weapons are left out:
a sheathed weapon isn't drawn (NpcAnimation::showWeapons), and the first
autoEquip has no weapon equipped to keep a shield off. Torches are equipped
by night and light (Actors::updateEquippedLight): not yet.

Race proportions (Npc::adjustScale): the drawn model is scaled sideways by
the race's weight and upwards by its height; its collision box isn't.
"""

from __future__ import annotations

import hashlib
import random
import struct
from dataclasses import dataclass

import actors
import anim

# ESM::PartReferenceType
PRT_HEAD, PRT_HAIR, PRT_NECK, PRT_CUIRASS, PRT_GROIN, PRT_SKIRT = range(6)
PRT_RHAND, PRT_LHAND, PRT_RWRIST, PRT_LWRIST, PRT_SHIELD = range(6, 11)
PRT_RFOREARM, PRT_LFOREARM, PRT_RUPPERARM, PRT_LUPPERARM = range(11, 15)
PRT_RFOOT, PRT_LFOOT, PRT_RANKLE, PRT_LANKLE, PRT_RKNEE, PRT_LKNEE = range(15, 21)
PRT_RLEG, PRT_LLEG, PRT_RPAULDRON, PRT_LPAULDRON, PRT_WEAPON, PRT_TAIL = range(21, 27)
PRT_COUNT = 27

# NpcAnimation's sPartList: the node each part hangs on (and, skinned, the
# shapes it takes: the hair's are "hair").
PART_BONES = (
    "Head", "Head", "Neck", "Chest", "Groin", "Groin", "Right Hand", "Left Hand",
    "Right Wrist", "Left Wrist", "Shield Bone", "Right Forearm", "Left Forearm",
    "Right Upper Arm", "Left Upper Arm", "Right Foot", "Left Foot", "Right Ankle",
    "Left Ankle", "Right Knee", "Left Knee", "Right Upper Leg", "Left Upper Leg",
    "Right Clavicle", "Left Clavicle", "Weapon Bone", "Tail",
)  # fmt: skip

# ESM::BodyPart::MeshPart -> the parts a race's skin fills with it.
MP_HEAD, MP_HAIR = 0, 1
MESH_PARTS = {
    2: (PRT_NECK,),
    3: (PRT_CUIRASS,),
    4: (PRT_GROIN,),
    5: (PRT_RHAND, PRT_LHAND),
    6: (PRT_RWRIST, PRT_LWRIST),
    7: (PRT_RFOREARM, PRT_LFOREARM),
    8: (PRT_RUPPERARM, PRT_LUPPERARM),
    9: (PRT_RFOOT, PRT_LFOOT),
    10: (PRT_RANKLE, PRT_LANKLE),
    11: (PRT_RKNEE, PRT_LKNEE),
    12: (PRT_RLEG, PRT_LLEG),
    14: (PRT_TAIL,),
}
BODY_FEMALE, BODY_NOT_PLAYABLE = 0x01, 0x02  # BYDT flags
BODY_SKIN = 0  # BYDT type

# MWWorld::InventoryStore slots
SLOT_HELMET, SLOT_CUIRASS, SLOT_GREAVES, SLOT_LPAULDRON, SLOT_RPAULDRON = range(5)
SLOT_LGAUNTLET, SLOT_RGAUNTLET, SLOT_BOOTS, SLOT_SHIRT, SLOT_PANTS = range(5, 10)
SLOT_SKIRT, SLOT_ROBE, SLOT_LRING, SLOT_RRING, SLOT_AMULET, SLOT_BELT = range(10, 16)
SLOT_CARRIED_RIGHT, SLOT_CARRIED_LEFT = 16, 17

# ESM::Armor type -> its slot (Armor::getEquipmentSlots)
ARMOR_SLOTS = {
    0: SLOT_HELMET, 1: SLOT_CUIRASS, 2: SLOT_LPAULDRON, 3: SLOT_RPAULDRON, 4: SLOT_GREAVES,
    5: SLOT_BOOTS, 6: SLOT_LGAUNTLET, 7: SLOT_RGAUNTLET, 8: SLOT_CARRIED_LEFT,
    9: SLOT_LGAUNTLET, 10: SLOT_RGAUNTLET,
}  # fmt: skip
# ESM::Armor type -> the GMST its weight class is measured against (getEquipmentSkill)
ARMOR_WEIGHTS = {
    0: "iHelmWeight", 1: "iCuirassWeight", 2: "iPauldronWeight", 3: "iPauldronWeight",
    4: "iGreavesWeight", 5: "iBootsWeight", 6: "iGauntletWeight", 7: "iGauntletWeight",
    8: "iShieldWeight", 9: "iGauntletWeight", 10: "iGauntletWeight",
}  # fmt: skip
CLOTHING_RING = 8
# ESM::Clothing type -> its slot (Clothing::getEquipmentSlots); rings take either hand
CLOTHING_SLOTS = {
    0: SLOT_PANTS, 1: SLOT_BOOTS, 2: SLOT_SHIRT, 3: SLOT_BELT, 4: SLOT_ROBE,
    5: SLOT_RGAUNTLET, 6: SLOT_LGAUNTLET, 7: SLOT_SKIRT, 9: SLOT_AMULET,
}  # fmt: skip

# updateParts' slots, in order, with their base priorities
PART_SLOTS = (
    (SLOT_ROBE, 11), (SLOT_SKIRT, 3), (SLOT_HELMET, 0), (SLOT_CUIRASS, 0), (SLOT_GREAVES, 0),
    (SLOT_LPAULDRON, 0), (SLOT_RPAULDRON, 0), (SLOT_BOOTS, 0), (SLOT_LGAUNTLET, 0),
    (SLOT_RGAUNTLET, 0), (SLOT_SHIRT, 0), (SLOT_PANTS, 0), (SLOT_CARRIED_LEFT, 0),
    (SLOT_CARRIED_RIGHT, 0),
)  # fmt: skip
ROBE_COVERS = (
    PRT_GROIN, PRT_SKIRT, PRT_RLEG, PRT_LLEG, PRT_RUPPERARM, PRT_LUPPERARM, PRT_RKNEE,
    PRT_LKNEE, PRT_RFOREARM, PRT_LFOREARM, PRT_CUIRASS,
)  # fmt: skip
SKIRT_COVERS = (PRT_GROIN, PRT_RLEG, PRT_LLEG)

# ESM::Skill indices
SKILL_MEDIUM_ARMOR, SKILL_HEAVY_ARMOR, SKILL_UNARMORED, SKILL_LIGHT_ARMOR = 2, 3, 17, 21
SKILL_COUNT = 27
# Each skill's specialization (0 combat, 1 magic, 2 stealth), as Morrowind.esm's SKIL say
SPECIALIZATIONS = (0,) * 9 + (1,) * 9 + (2,) * 9
VAMPIRISM = 133  # ESM::MagicEffect::Vampirism

RACE_BEAST = 0x02  # RADT flags
NPC_FEMALE = 0x01  # NPC_ FLAG
ITEM_LEVELLED_EACH, ITEM_LEVELLED_ALL = 0x01, 0x02  # ESM::ItemLevList flags
PLAYER_LEVEL = 1  # a new game's

# Settings: Models (OpenMW's defaults)
BASE_ANIM = "meshes\\base_anim.nif"
BASE_ANIM_FEMALE = "meshes\\base_anim_female.nif"
BASE_ANIM_KNA = "meshes\\base_animkna.nif"
XBASE_ANIM = "meshes\\xbase_anim.nif"
XARGONIAN_SWIM_KNA = "meshes\\xargonian_swimkna.nif"

GMST_DEFAULTS = {
    "fUnarmoredBase1": 0.1,
    "fUnarmoredBase2": 0.065,
    "iBaseArmorSkill": 30.0,
    "fLightMaxMod": 0.6,
    "fMedMaxMod": 0.9,
    "iHelmWeight": 5.0,
    "iCuirassWeight": 30.0,
    "iPauldronWeight": 10.0,
    "iGreavesWeight": 15.0,
    "iBootsWeight": 20.0,
    "iGauntletWeight": 5.0,
    "iShieldWeight": 15.0,
}


@dataclass(frozen=True)
class Part:
    prt: int  # ESM::PartReferenceType
    model: str  # its game path
    bone: str  # the skeleton node it hangs on
    filter: str  # a skinned part's shapes: those named so (or "tri " so)


@dataclass(frozen=True)
class Look:
    """What an NPC is drawn with: everything its model depends on."""

    skeleton: str  # game path
    sources: tuple[str, ...]  # .kf files, in OpenMW's order
    parts: tuple[Part, ...]  # in part order

    def pack_name(self, group: str = actors.IDLE) -> str:
        """Its model's pack name; a dead one's lies in its death's last pose,
        a copy named after the group (as creatures' are)."""
        digest = hashlib.sha1(repr(self).encode()).hexdigest()[:16]
        return f"meshes/npcs/{digest}" + ("" if group == actors.IDLE else f".{group}") + ".gmd"


@dataclass
class Npc:
    look: Look
    scale: tuple[float, float]  # the race's weight and height (Npc::adjustScale)
    collision: str  # the model its box comes from (Npc::getModel), corrected
    plain: str  # that model, uncorrected
    dead: bool  # no health in its record


@dataclass(frozen=True)
class BodyPart:
    id: str
    part: int  # MeshPart
    vampire: bool
    flags: int
    type: int
    race: str  # lowercase
    model: str  # game path


@dataclass(frozen=True)
class Item:
    id: str
    kind: str  # "ARMO" or "CLOT"
    type: int
    weight: float
    value: int
    health: int  # armor's; clothing's is none
    rating: int  # armor's
    parts: tuple[tuple[int, str, str], ...]  # (PRT, male BODY, female BODY)


def _f32(data: bytes, at: int) -> float:
    return struct.unpack_from("<f", data, at)[0]


def _i32(data: bytes, at: int) -> int:
    return struct.unpack_from("<i", data, at)[0]


def gmst(world, name: str) -> float:
    """A game setting as a float (getFloat: an integer one, converted)."""
    rec = world.get("GMST", name)
    if rec is not None:
        for tag, fmt in (("FLTV", "<f"), ("INTV", "<i")):
            sub = rec.first(tag)
            if sub is not None and len(sub.data) >= 4:
                return float(struct.unpack_from(fmt, sub.data)[0])
    return GMST_DEFAULTS[name]


def round_ieee_754(x: float) -> float:
    """OpenMW's round_ieee_754: halves round to even."""
    return float(round(x))


def body_parts(world) -> dict[str, BodyPart]:
    """Every BODY record, by lowercase ID, in ID order."""
    out = {}
    for key in sorted(k for k in world.records if len(k) == 2 and k[0] == "BODY"):
        rec, _source = world.records[key]
        if rec.deleted:
            continue
        data = rec.first("BYDT")
        if data is None or len(data.data) < 4:
            continue
        part, vampire, flags, kind = data.data[:4]
        out[key[1]] = BodyPart(
            key[1],
            part,
            bool(vampire),
            flags,
            kind,
            (rec.string("FNAM") or "").lower(),
            actors.game_path(rec.string("MODL") or ""),
        )
    return out


def first_person(part: BodyPart) -> bool:
    """ESM::isFirstPersonBodyPart"""
    return part.id.endswith(".1st")


def race_skin(parts: dict[str, BodyPart], race: str, female: bool) -> list[BodyPart | None]:
    """getBodyParts for the third person: the race's skin for each part.
    A woman's falls back on a man's where her race has none."""
    out: list[BodyPart | None] = [None] * PRT_COUNT
    for bp in parts.values():
        if bp.flags & BODY_NOT_PLAYABLE or bp.type != BODY_SKIN or bp.race != race.lower():
            continue
        if first_person(bp) or bp.part not in MESH_PARTS:
            continue
        is_female = bool(bp.flags & BODY_FEMALE)
        for prt in MESH_PARTS[bp.part]:
            if female and not is_female:
                if out[prt] is None:
                    out[prt] = bp
            elif female == is_female:
                out[prt] = bp
    return out


def vampire_head(parts: dict[str, BodyPart], race: str, female: bool) -> BodyPart | None:
    """getVampireHead: the race's last vampire head of that sex."""
    found = None
    for bp in parts.values():
        if (
            bp.vampire
            and bp.type == BODY_SKIN
            and bp.part == MP_HEAD
            and female == bool(bp.flags & BODY_FEMALE)
            and bp.race == race.lower()
        ):
            found = bp
    return found


def read_item(world, item_id: str) -> Item | None:
    """An ARMO or CLOT record, as autoEquip and updateParts read it."""
    for kind, tag in (("ARMO", "AODT"), ("CLOT", "CTDT")):
        rec = world.get(kind, item_id)
        if rec is None:
            continue
        data = rec.first(tag)
        if data is None or len(data.data) < (24 if kind == "ARMO" else 12):
            return None
        d = data.data
        parts: list[tuple[int, str, str]] = []
        for sub in rec.subrecords:
            if sub.tag == "INDX" and sub.data:
                parts.append((sub.data[0], "", ""))
            elif sub.tag in ("BNAM", "CNAM") and parts:
                prt, male, female = parts[-1]
                name = sub.zstring().lower()
                parts[-1] = (prt, name, female) if sub.tag == "BNAM" else (prt, male, name)
        if kind == "ARMO":
            kind_, weight, value, health, _enchant, rating = struct.unpack_from("<ifiiii", d)
        else:
            kind_, weight, value = _i32(d, 0), _f32(d, 4), struct.unpack_from("<H", d, 8)[0]
            health = rating = 0
        return Item(item_id, kind, kind_, weight, value, health, rating, tuple(parts))
    return None


def levelled_item(world, lev, rng: random.Random, level: int = PLAYER_LEVEL) -> str:
    """getLevelledItem: an item from a levelled list (LEVI), or "" for
    none. rng stands in for OpenMW's generator: its rolls are the same
    kind (0 to 99 against the chance of none; then one of the candidates)."""
    for _ in range(64):  # lists inside lists, as deep as a damaged file goes
        flags = chance = 0
        items: list[tuple[str, int]] = []
        for sub in lev.subrecords:
            if sub.tag == "DATA" and len(sub.data) >= 4:
                flags = _i32(sub.data, 0)
            elif sub.tag == "NNAM" and sub.data:
                chance = sub.data[0]
            elif sub.tag == "INAM":
                items.append((sub.zstring().lower(), 0))
            elif sub.tag == "INTV" and items and len(sub.data) >= 2:
                items[-1] = (items[-1][0], struct.unpack_from("<H", sub.data)[0])
        if rng.randrange(100) < chance:
            return ""
        highest = max((lv for _id, lv in items if lv <= level), default=0)
        every = bool(flags & ITEM_LEVELLED_ALL)
        candidates = [i for i, lv in items if level >= lv and (every or lv == highest)]
        if not candidates:
            return ""
        item = candidates[rng.randrange(len(candidates))]
        nested = world.get("LEVI", item)
        if nested is None:
            return item
        lev = nested
    return ""


def inventory(world, npc, rng: random.Random) -> list[str]:
    """ContainerStore::fill: the item IDs an NPC starts with, in the order
    they were first added, levelled lists resolved."""
    out: list[str] = []

    def add(item_id: str, count: int, top: bool) -> None:
        if count == 0:
            return
        lev = world.get("LEVI", item_id)
        if lev is None:
            if item_id not in out:
                out.append(item_id)
            return
        flags = 0
        data = lev.first("DATA")
        if data is not None and len(data.data) >= 4:
            flags = _i32(data.data, 0)
        if top and abs(count) > 1 and flags & ITEM_LEVELLED_EACH:
            for _ in range(abs(count)):
                add(item_id, 1 if count > 0 else -1, True)
            return
        chosen = levelled_item(world, lev, rng)
        if chosen:
            add(chosen, count, False)

    for sub in npc.subrecords:
        if sub.tag == "NPCO" and len(sub.data) >= 36:
            count = _i32(sub.data, 0)
            name = sub.data[4:36].split(b"\0", 1)[0].decode("cp1252", "replace").lower()
            add(name, count, True)
    return out


def npc_skills(world, npc) -> list[float]:
    """The NPC's skills: its record's, or autoCalculateSkills' from its
    class, race and level for an autocalculated one (a 12-byte NPDT)."""
    npdt = npc.first("NPDT")
    data = npdt.data if npdt is not None else b""
    if len(data) >= 37 and len(data) != 12:
        return [float(b) for b in data[10:37]]
    level = struct.unpack_from("<h", data)[0] if len(data) >= 2 else 1
    skills = [0.0] * SKILL_COUNT
    cls = world.get("CLAS", npc.string("CNAM") or "")
    cldt = cls.first("CLDT") if cls is not None else None
    if cldt is None or len(cldt.data) < 52:
        return skills
    specialization = _i32(cldt.data, 8)
    pairs = [struct.unpack_from("<2i", cldt.data, 12 + 8 * k) for k in range(5)]
    minor = [p[0] for p in pairs]
    major = [p[1] for p in pairs]
    for s in minor:
        if 0 <= s < SKILL_COUNT:
            skills[s] += 10
    for s in major:
        if 0 <= s < SKILL_COUNT:
            skills[s] += 25
    race = world.get("RACE", npc.string("RNAM") or "")
    radt = race.first("RADT") if race is not None else None
    bonuses: dict[int, int] = {}
    if radt is not None and len(radt.data) >= 56:
        for k in range(7):
            skill, bonus = struct.unpack_from("<2i", radt.data, 8 * k)
            bonuses.setdefault(skill, bonus)
    specs = skill_specializations(world)
    for s in range(SKILL_COUNT):
        major_mult = 1.0 if s in minor or s in major else 0.1
        spec_mult, spec_bonus = (0.5, 5) if specs[s] == specialization else (0.0, 0)
        value = skills[s] + 5 + bonuses.get(s, 0) + spec_bonus
        # OpenMW's sum is in float: the multipliers are floats
        skills[s] = min(
            round_ieee_754(value + (level - 1) * _float32(major_mult + spec_mult)), 100.0
        )
    return skills


def _float32(x: float) -> float:
    return struct.unpack("<f", struct.pack("<f", x))[0]


def skill_specializations(world) -> list[int]:
    """Each skill's specialization, from the SKIL records (SKDT)."""
    out = list(SPECIALIZATIONS)
    for s in range(SKILL_COUNT):
        rec = world.get("SKIL", s)
        skdt = rec.first("SKDT") if rec is not None else None
        if skdt is not None and len(skdt.data) >= 8:
            out[s] = _i32(skdt.data, 4)
    return out


class Npcs:
    """Every NPC record, and what OpenMW draws it with."""

    def __init__(self, world, vfs):
        self.world = world
        self.vfs = vfs
        self.parts = body_parts(world)
        self.settings = {name: gmst(world, name) for name in GMST_DEFAULTS}
        self.swim_scale = actors.swim_height_scale(world)
        self.by_id: dict[str, Npc] = {}
        self._skins: dict[tuple[str, bool], list] = {}
        for key, (rec, _source) in world.records.items():
            if len(key) != 2 or key[0] != "NPC_" or rec.deleted:
                continue
            npc = self.npc(key[1], rec)
            if npc is not None:
                self.by_id[key[1]] = npc
        self._boxes: dict[tuple[str, str], tuple | None] = {}
        self._groups: dict[tuple[str, ...], set[str]] = {}

    def skin(self, race: str, female: bool) -> list:
        key = (race.lower(), female)
        if key not in self._skins:
            self._skins[key] = race_skin(self.parts, race, female)
        return self._skins[key]

    def npc(self, npc_id: str, rec) -> Npc | None:
        race_id = rec.string("RNAM") or ""
        race = self.world.get("RACE", race_id)
        if race is None:
            return None  # OpenMW can't draw it either
        flag = rec.first("FLAG")
        female = bool(flag is not None and len(flag.data) >= 4 and _i32(flag.data, 0) & NPC_FEMALE)
        radt = race.first("RADT")
        beast, scale = False, (1.0, 1.0)
        if radt is not None and len(radt.data) >= 140:
            height = _f32(radt.data, 124 if female else 120)
            weight = _f32(radt.data, 132 if female else 128)
            beast = bool(_i32(radt.data, 136) & RACE_BEAST)
            scale = (weight, height)

        default = BASE_ANIM_KNA if beast else BASE_ANIM_FEMALE if female else BASE_ANIM
        skeleton, _ = actors.corrected_model(default, self.vfs)
        smodel, custom = skeleton, False
        modl = rec.string("MODL")
        if modl:
            model = actors.game_path(modl)
            custom = model not in (BASE_ANIM, BASE_ANIM_FEMALE, BASE_ANIM_KNA)
            smodel, _ = actors.corrected_model(model, self.vfs)
        sources = [XBASE_ANIM]
        if skeleton != XBASE_ANIM:
            sources.append(skeleton)
        if custom:
            sources.append(smodel)
        if beast and "argonian" in race_id.lower():
            sources.append(XARGONIAN_SWIM_KNA)
        kfs = tuple(s[:-4] + ".kf" for s in sources if s[:-4] + ".kf" in self.vfs)

        parts = self.dress(npc_id, rec, race_id, female, beast)
        plain = BASE_ANIM_KNA if beast else BASE_ANIM  # Npc::getModel
        collision, _ = actors.corrected_model(plain, self.vfs)
        npdt = rec.first("NPDT")
        dead = (
            npdt is not None
            and len(npdt.data) == 52
            and struct.unpack_from("<H", npdt.data, 38)[0] == 0
        )
        return Npc(Look(smodel, kfs, parts), scale, collision, plain, dead)

    def vampire(self, rec) -> bool:
        """getNpcType's Type_Vampire: a spell of its with Vampirism."""
        for sub in rec.subrecords:
            if sub.tag != "NPCS":
                continue
            spell = self.world.get("SPEL", sub.zstring().lower())
            for effect in spell.subrecords if spell is not None else ():
                if effect.tag == "ENAM" and len(effect.data) >= 2:
                    if struct.unpack_from("<h", effect.data)[0] == VAMPIRISM:
                        return True
        return False

    def equip(self, npc_id: str, rec, race_id: str, beast: bool) -> dict[int, Item]:
        """autoEquipArmor: the armor and clothing in each slot."""
        items = [
            read_item(self.world, i) for i in inventory(self.world, rec, random.Random(npc_id))
        ]
        armor = [i for i in items if i is not None and i.kind == "ARMO"]
        clothing = [i for i in items if i is not None and i.kind == "CLOT"]
        skills = npc_skills(self.world, rec)
        g = self.settings
        unarmored = skills[SKILL_UNARMORED]
        unarmored_rating = max(
            (g["fUnarmoredBase1"] * unarmored) * (g["fUnarmoredBase2"] * unarmored), 0.0
        )
        unarmored_rating = _float32(unarmored_rating)

        def rating(item: Item) -> float:
            if item.weight == 0:
                return float(item.rating)
            weight = float(int(g[ARMOR_WEIGHTS[item.type]] // 1))
            if item.weight <= weight * g["fLightMaxMod"] + 0.0005:
                skill = SKILL_LIGHT_ARMOR
            elif item.weight <= weight * g["fMedMaxMod"] + 0.0005:
                skill = SKILL_MEDIUM_ARMOR
            else:
                skill = SKILL_HEAVY_ARMOR
            return _float32(item.rating * skills[skill] / _float32(int(g["iBaseArmorSkill"])))

        slots: dict[int, Item] = {}
        for item in armor + clothing:
            is_armor = item.kind == "ARMO"
            if is_armor and rating(item) <= unarmored_rating:
                continue
            if is_armor and (item.health == 0 or item.type not in ARMOR_SLOTS):
                continue
            if not is_armor and item.type != CLOTHING_RING and item.type not in CLOTHING_SLOTS:
                continue
            if beast and any(p in (PRT_HEAD, PRT_LFOOT, PRT_RFOOT) for p, _m, _f in item.parts):
                continue
            if is_armor:
                choices = [ARMOR_SLOTS[item.type]]
            elif item.type == CLOTHING_RING:
                choices = [SLOT_LRING, SLOT_RRING]
            else:
                choices = [CLOTHING_SLOTS[item.type]]
            for slot in choices:
                old = slots.get(slot)
                if old is not None:
                    if not is_armor:
                        if old.kind != "CLOT":
                            continue
                        if slot == SLOT_LRING:
                            right = slots.get(SLOT_RRING)
                            if right is None or right.value <= old.value:
                                continue
                        if item.value <= old.value:
                            continue
                    elif old.kind == "ARMO":
                        if old.type == item.type:
                            if rating(item) <= rating(old):
                                continue
                        elif old.type < item.type:
                            continue
                slots[slot] = item
                break
        return slots

    def dress(self, npc_id: str, rec, race_id: str, female: bool, beast: bool) -> tuple[Part, ...]:
        """updateParts: each part's model, by priority."""
        priority = [0] * PRT_COUNT
        models: list[str | None] = [None] * PRT_COUNT

        def add(prt: int, prio: int, model: str) -> None:
            if prio <= priority[prt]:
                return
            priority[prt] = prio
            models[prt] = model

        def reserve(prt: int, prio: int) -> None:
            if prio > priority[prt]:
                priority[prt] = prio
                models[prt] = None

        slots = self.equip(npc_id, rec, race_id, beast)
        for slot, base in PART_SLOTS:
            item = slots.get(slot)
            if item is None:
                continue
            prio = ((base + 1) << 1) + (1 if item.kind == "ARMO" else 0)
            for prt, male, fem in item.parts:
                if prt >= PRT_COUNT:
                    continue
                bp = self.parts.get(fem) if female and fem else None
                if bp is None and male:
                    bp = self.parts.get(male)
                if bp is not None:
                    add(prt, prio, bp.model)
                else:
                    reserve(prt, prio)
            if slot == SLOT_ROBE:
                for prt in ROBE_COVERS:
                    reserve(prt, prio)
            elif slot == SLOT_SKIRT:
                for prt in SKIRT_COVERS:
                    reserve(prt, prio)

        head = self.parts.get((rec.string("BNAM") or "").lower())
        hair = self.parts.get((rec.string("KNAM") or "").lower())
        head_model = head.model if head is not None else ""
        if self.vampire(rec):
            vamp = vampire_head(self.parts, race_id, female)
            if vamp is not None:
                head_model = vamp.model
        if priority[PRT_HEAD] < 1 and head_model:
            add(PRT_HEAD, 1, head_model)
        if priority[PRT_HAIR] < 1 and priority[PRT_HEAD] <= 1 and hair is not None:
            add(PRT_HAIR, 1, hair.model)
        skin = self.skin(race_id, female)
        for prt in range(PRT_NECK, PRT_COUNT):
            if priority[prt] < 1 and skin[prt] is not None:
                add(prt, 1, skin[prt].model)
        return tuple(
            Part(prt, model, PART_BONES[prt], "hair" if prt == PRT_HAIR else PART_BONES[prt])
            for prt, model in enumerate(models)
            if model
        )

    def box(self, npc_id: str):
        """(half extents, center) of its collision box, or None."""
        n = self.by_id[npc_id]
        key = (n.collision, n.plain)
        if key not in self._boxes:
            self._boxes[key] = actors.actor_shape(self.vfs, n.collision, n.plain)
        return self._boxes[key]

    def swimming(self, npc_id: str, z: float, ref_scale: float, water: float | None) -> bool:
        """World::isSwimming where it's placed: fSwimHeightScale of its box's
        height above its feet is below the water."""
        box = self.box(npc_id)
        if water is None or box is None:
            return False
        return z + self.swim_scale * 2.0 * box[0][2] * ref_scale < water

    def groups(self, npc_id: str) -> set[str]:
        """The groups its animation sources have (Animation::hasAnimation)."""
        key = self.by_id[npc_id].look.sources
        if key not in self._groups:
            found: set[str] = set()
            for name in key:
                kf = actors.read_kf(self.vfs, name)
                if kf is None:
                    continue
                for group in {text.split(": ", 1)[0] for _t, text in kf.text_keys if ": " in text}:
                    if anim.group_times(kf.text_keys, group) is not None:
                        found.add(group)
            self._groups[key] = found
        return self._groups[key]

    def group(self, npc_id: str, z: float, ref_scale: float, water: float | None) -> str:
        """What it plays: its idle; a dead one, its death as a creature's
        (swimdeath if it's swimming and has one, else death1, where OpenMW
        picks one of death1 to death5 at random)."""
        if not self.by_id[npc_id].dead:
            return actors.IDLE
        groups = self.groups(npc_id)
        if "swimdeath" in groups and self.swimming(npc_id, z, ref_scale, water):
            return "swimdeath"
        return "death1" if "death1" in groups else actors.IDLE

    def placed(self, world):
        """Each placed NPC as (cell header, object ID (lowercase), z,
        reference scale), deleted ones left out."""
        from esm import cell_key

        for cell in world.cells.values():
            if cell_key(cell.header) is None:
                continue
            for ref in cell.refs.values():
                subs = ref.subrecords
                if any(s.tag == "DELE" for s in subs):
                    continue
                obj = next((s.zstring() for s in subs if s.tag == "NAME"), "").lower()
                if obj not in self.by_id:
                    continue
                data = next((s.data for s in subs if s.tag == "DATA" and len(s.data) >= 24), None)
                xscl = next((s.data for s in subs if s.tag == "XSCL" and len(s.data) >= 4), None)
                z = struct.unpack_from("<f", data, 8)[0] if data else 0.0
                yield cell.header, obj, z, (struct.unpack_from("<f", xscl)[0] if xscl else 1.0)

    def looks(self, world) -> dict[str, tuple[Look, str]]:
        """Pack name -> (look, group), for every look and group a placed NPC
        has (the idle; a dead one's death): what pack build converts."""
        out: dict[str, tuple[Look, str]] = {}
        for header, obj, z, ref_scale in self.placed(world):
            look = self.by_id[obj].look
            group = self.group(obj, z, ref_scale, actors.cell_water(header))
            out.setdefault(look.pack_name(group), (look, group))
        return out

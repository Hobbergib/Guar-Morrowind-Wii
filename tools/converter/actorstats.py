"""What a creature or NPC needs to move by itself, worked out as OpenMW does
when it's first put in the world: how fast it walks, runs, swims and flies,
the AI packages it starts with, and how near it greets the player
(greetings.py).

The speeds are OpenMW's formulas (apps/openmw/mwclass/npc.cpp and
creature.cpp: getWalkSpeed, getRunSpeed, getSwimSpeed, getMaxSpeed) from the
game's settings, the actor's Speed, Athletics and Strength, and how much it
carries. An NPC's attributes and skills are its record's, or worked out from
its class, race and level for an autocalculated one
(autoCalculateAttributes, autoCalculateSkills). One that carries more than it
can doesn't move at all.

Left out until there are spells: abilities and worn enchantments that change
these stats.

The packages (AiSequence::fill) are the record's AI_W, AI_T, AI_F, AI_E and
AI_A, in order; a package that has ended goes to the back if it repeats.
"""

from __future__ import annotations

import random
import struct
from dataclasses import dataclass

# ESM::Attribute indices
STRENGTH, SPEED = 0, 4
ATTRIBUTE_COUNT = 8
SKILL_ATHLETICS, SKILL_ACROBATICS = 8, 20
SKILL_COUNT = 27
# Each skill's specialization (0 combat, 1 magic, 2 stealth), as Morrowind.esm's SKIL say
SPECIALIZATIONS = (0,) * 9 + (1,) * 9 + (2,) * 9
# Each skill's attribute, as Morrowind.esm's SKIL records say
SKILL_ATTRIBUTES = (
    3, 0, 5, 5, 0, 0, 0, 5, 4, 5, 1, 2, 2, 1, 6, 2, 1, 4, 3, 3, 0, 3, 4, 4, 6, 6, 4,
)  # fmt: skip

NPC_FEMALE = 0x01  # NPC_ FLAG
ITEM_LEVELLED_EACH, ITEM_LEVELLED_ALL = 0x01, 0x02  # ESM::ItemLevList flags
MOST_PICKS = 10_000  # from a list that picks each time: more is a damaged record's
CREATURE_LEVELLED_ALL = 0x01  # ESM::CreatureLevList's: the other way round
PLAYER_LEVEL = 1  # a new game's: what levelled items are chosen for

# ESM::Creature's flags, in FLAG's low byte
BIPEDAL, SWIMS, FLIES, WALKS = 0x01, 0x10, 0x20, 0x40

GMSTS = {  # Morrowind.esm's values, unless the load order says
    "fMinWalkSpeed": 100.0,
    "fMaxWalkSpeed": 200.0,
    "fMinWalkSpeedCreature": 5.0,
    "fMaxWalkSpeedCreature": 300.0,
    "fMinFlySpeed": 5.0,
    "fMaxFlySpeed": 300.0,
    "fEncumberedMoveEffect": 0.3,
    "fEncumbranceStrMult": 5.0,
    "fBaseRunMultiplier": 1.75,
    "fAthleticsRunBonus": 1.0,
    "fSwimRunBase": 0.5,
    "fSwimRunAthleticsMult": 0.1,
    "fJumpMoveBase": 0.5,
    "fJumpMoveMult": 0.5,
}
CREATURE_CAPACITY = 5.0  # Creature::getCapacity: five times its Strength

# Where each kind of item keeps its weight: (subrecord, offset)
ITEM_WEIGHTS = {
    "ALCH": ("ALDT", 0), "APPA": ("AADT", 8), "ARMO": ("AODT", 4), "BOOK": ("BKDT", 0),
    "CLOT": ("CTDT", 4), "INGR": ("IRDT", 0), "LIGH": ("LHDT", 0), "LOCK": ("LKDT", 0),
    "MISC": ("MCDT", 0), "PROB": ("PBDT", 0), "REPA": ("RIDT", 0), "WEAP": ("WPDT", 0),
}  # fmt: skip

WANDER, TRAVEL, FOLLOW, ESCORT, ACTIVATE = 1, 2, 3, 4, 5


@dataclass(frozen=True)
class Package:
    """An AI package, as its record has it."""

    kind: int
    repeats: bool = False
    distance: int = 0  # wander: how far from where it starts, in units
    duration: int = 0  # hours (0: for ever)
    time: int = 0  # wander: an hour of the day the game ignores
    idles: tuple[int, ...] = (0,) * 8  # wander: the chance of idle2 to idle9, in 100
    position: tuple[float, float, float] = (0.0, 0.0, 0.0)  # travel, follow, escort: where to
    target: str = ""  # follow, escort, activate: an object's ID
    cell: str = ""  # follow, escort: the interior the position is in


@dataclass(frozen=True)
class Stats:
    """Units a second; flags as ESM::Creature's (an NPC: walks and swims)."""

    walk: float
    run: float
    swim: float  # swimming at a walk
    fly: float  # 0: it doesn't fly
    flags: int
    packages: tuple[Package, ...]
    fall: float = 1.0  # what its speed is multiplied by in the air
    hello: int = 0  # its Hello setting: from how near it greets the player
    speaks: bool = False  # it has something to say to that (greetings.Hellos)


def _f32(data: bytes, at: int) -> float:
    return struct.unpack_from("<f", data, at)[0]


def _i32(data: bytes, at: int) -> int:
    return struct.unpack_from("<i", data, at)[0]


def round_ieee_754(x: float) -> float:
    """OpenMW's round_ieee_754: halves round to even."""
    return float(round(x))


def settings(world) -> dict[str, float]:
    out = dict(GMSTS)
    for name in out:
        rec = world.get("GMST", name)
        for tag, fmt in (("FLTV", "<f"), ("INTV", "<i")):
            sub = rec.first(tag) if rec is not None else None
            if sub is not None and len(sub.data) >= 4:
                out[name] = float(struct.unpack_from(fmt, sub.data)[0])
    return out


def packages(rec) -> tuple[Package, ...]:
    """AIPackageList::add, a record's packages in order."""
    out: list[Package] = []

    def text(data: bytes) -> str:
        return data.split(b"\0", 1)[0].decode("cp1252", "replace")

    for sub in rec.subrecords:
        d = sub.data
        if sub.tag == "AI_W" and len(d) >= 14:
            distance, duration, time = struct.unpack_from("<hhB", d)
            out.append(
                Package(
                    WANDER,
                    bool(d[13]),
                    distance=max(distance, 0),
                    duration=max(duration, 0),
                    time=time,
                    idles=tuple(d[5:13]),
                )
            )
        elif sub.tag == "AI_T" and len(d) >= 13:
            out.append(Package(TRAVEL, bool(d[12]), position=struct.unpack_from("<3f", d)))
        elif sub.tag in ("AI_F", "AI_E") and len(d) >= 47:
            out.append(
                Package(
                    FOLLOW if sub.tag == "AI_F" else ESCORT,
                    bool(d[46]),
                    duration=max(struct.unpack_from("<h", d, 12)[0], 0),
                    position=struct.unpack_from("<3f", d),
                    target=text(d[14:46]),
                )
            )
        elif sub.tag == "AI_A" and len(d) >= 33:
            out.append(Package(ACTIVATE, bool(d[32]), target=text(d[:32])))
        elif sub.tag == "CNDT" and out:
            last = out.pop()
            out.append(Package(**{**last.__dict__, "cell": sub.zstring()}))
    return tuple(out)


def levelled(world, lev, rng: random.Random, level: int = PLAYER_LEVEL) -> str:
    """getLevelledItem: an item from a levelled list (LEVI) or a creature
    from one of those (LEVC), or "" for none. rng stands in for OpenMW's
    generator: its rolls are the same kind (0 to 99 against the chance of
    none; then one of the candidates)."""
    for _ in range(64):  # lists inside lists, as deep as a damaged file goes
        flags = chance = 0
        items: list[tuple[str, int]] = []
        for sub in lev.subrecords:
            if sub.tag == "DATA" and len(sub.data) >= 4:
                flags = _i32(sub.data, 0)
            elif sub.tag == "NNAM" and sub.data:
                chance = sub.data[0]
            elif sub.tag in ("INAM", "CNAM"):
                items.append((sub.zstring().lower(), 0))
            elif sub.tag == "INTV" and items and len(sub.data) >= 2:
                items[-1] = (items[-1][0], struct.unpack_from("<H", sub.data)[0])
        if rng.randrange(100) < chance:
            return ""
        highest = max((lv for _id, lv in items if lv <= level), default=0)
        every = bool(flags & (CREATURE_LEVELLED_ALL if lev.type == "LEVC" else ITEM_LEVELLED_ALL))
        candidates = [i for i, lv in items if level >= lv and (every or lv == highest)]
        if not candidates:
            return ""
        item = candidates[rng.randrange(len(candidates))]
        nested = world.get("LEVI", item) or world.get("LEVC", item)
        if nested is None:
            return item
        lev = nested
    return ""


def inventory(world, npc, rng: random.Random) -> list[str]:
    """The item IDs an NPC starts with, in the order they were first added."""
    return list(carried(world, npc, rng))


def placed_creature(world, ref_id, obj: str) -> str:
    """The creature that stands where a reference (its ID) places obj: one of
    a levelled list's (LEVC), "" for nobody; anything else is itself. The
    dice fall the same way for the same place at every build."""
    lev = world.get("LEVC", obj)
    if lev is None:
        return obj
    return levelled(world, lev, random.Random(f"{ref_id[0]} {ref_id[1]}"))


def item_entries(rec) -> list[tuple[str, int]]:
    """What a person's, creature's or container's record says it starts with:
    the ID of an item or a list of them, and how many (below 0: a shop's,
    restocked)."""
    return [
        (sub.data[4:36].split(b"\0", 1)[0].decode("cp1252", "replace").lower(), _i32(sub.data, 0))
        for sub in rec.subrecords
        if sub.tag == "NPCO" and len(sub.data) >= 36
    ]


def picks_each(lev) -> bool:
    """Whether several of a levelled list are each picked for themselves."""
    data = lev.first("DATA")
    return (
        data is not None and len(data.data) >= 4 and bool(_i32(data.data, 0) & ITEM_LEVELLED_EACH)
    )


def given(world, item_id: str, count: int, rng: random.Random, top: bool = True):
    """ContainerStore::addInitialItem: the items (and how many) an entry
    gives, a levelled list's picked."""
    if count == 0:
        return
    lev = world.get("LEVI", item_id)
    if lev is None:
        yield item_id, count
        return
    if top and abs(count) > 1 and picks_each(lev):
        for _ in range(min(abs(count), MOST_PICKS)):
            yield from given(world, item_id, 1 if count > 0 else -1, rng, True)
        return
    chosen = levelled(world, lev, rng)
    if chosen:
        yield from given(world, chosen, count, rng, False)


def carried(world, npc, rng: random.Random) -> dict[str, int]:
    """ContainerStore::fill: the items an NPC or creature starts with and how
    many of each, in the order they were first added, levelled lists
    resolved."""
    out: dict[str, int] = {}
    for entry_id, entry_count in item_entries(npc):
        for item_id, count in given(world, entry_id, entry_count, rng):
            out[item_id] = out.get(item_id, 0) + abs(count)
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


def carried_weight(world, rec, name: str) -> float:
    """What the actor carries weighs, its levelled items chosen as its look's
    are (inventory)."""
    total = 0.0
    for item, count in carried(world, rec, random.Random(name)).items():
        for kind, (tag, at) in ITEM_WEIGHTS.items():
            found = world.get(kind, item)
            data = found.first(tag) if found is not None else None
            if data is not None and len(data.data) >= at + 4:
                total += count * _f32(data.data, at)
                break
    return total


def encumbrance(weight: float, capacity: float) -> float:
    """Class::getNormalizedEncumbrance: above 1, too much to move."""
    if weight == 0.0:
        return 0.0
    return weight / capacity if capacity else 1.0 + 1e-6


def npc_attributes(world, rec) -> list[float]:
    """The NPC's attributes: its record's, or autoCalculateAttributes'."""
    npdt = rec.first("NPDT")
    data = npdt.data if npdt is not None else b""
    if len(data) >= 37 and len(data) != 12:
        return [float(b) for b in data[2:10]]
    level = struct.unpack_from("<h", data)[0] if len(data) >= 2 else 1
    out = [0.0] * ATTRIBUTE_COUNT
    race = world.get("RACE", rec.string("RNAM") or "")
    radt = race.first("RADT") if race is not None else None
    flag = rec.first("FLAG")
    female = flag is not None and len(flag.data) >= 4 and _i32(flag.data, 0) & NPC_FEMALE
    if radt is not None and len(radt.data) >= 120:
        for a in range(ATTRIBUTE_COUNT):
            out[a] = float(_i32(radt.data, 56 + 8 * a + (4 if female else 0)))
    cls = world.get("CLAS", rec.string("CNAM") or "")
    cldt = cls.first("CLDT") if cls is not None else None
    if cldt is None or len(cldt.data) < 52:
        return out
    for a in struct.unpack_from("<2i", cldt.data):
        if 0 <= a < ATTRIBUTE_COUNT:
            out[a] += 10
    pairs = [struct.unpack_from("<2i", cldt.data, 12 + 8 * k) for k in range(5)]
    minor, major = {p[0] for p in pairs}, {p[1] for p in pairs}
    governed = skill_attributes(world)
    for a in range(ATTRIBUTE_COUNT):
        growth = 0.0
        for s in range(SKILL_COUNT):
            if governed[s] == a:
                add = 1.0 if s in major else 0.5 if s in minor else 0.2
                growth = _float32(growth + _float32(add))  # OpenMW adds in floats
        out[a] = min(round_ieee_754(_float32(out[a] + (level - 1) * growth)), 100.0)
    return out


def skill_attributes(world) -> list[int]:
    """Each skill's attribute, from the SKIL records (SKDT)."""
    out = list(SKILL_ATTRIBUTES)
    for s in range(SKILL_COUNT):
        rec = world.get("SKIL", s)
        skdt = rec.first("SKDT") if rec is not None else None
        if skdt is not None and len(skdt.data) >= 8:
            out[s] = _i32(skdt.data, 0)
    return out


def _swim(g: dict[str, float], walk: float, athletics: float) -> float:
    """Actor::getSwimSpeedImpl"""
    return walk * (g["fSwimRunBase"] + 0.01 * athletics * g["fSwimRunAthleticsMult"])


def _fall(g: dict[str, float], acrobatics: float) -> float:
    """CharacterController::update, for one that isn't on the ground"""
    return min(g["fJumpMoveBase"] + g["fJumpMoveMult"] * acrobatics / 100.0, 1.0)


def npc_stats(world, g: dict[str, float], rec, name: str) -> Stats:
    attributes, skills = npc_attributes(world, rec), npc_skills(world, rec)
    load = encumbrance(
        carried_weight(world, rec, name), attributes[STRENGTH] * g["fEncumbranceStrMult"]
    )
    walk = g["fMinWalkSpeed"] + 0.01 * attributes[SPEED] * (g["fMaxWalkSpeed"] - g["fMinWalkSpeed"])
    walk = max(walk * (1.0 - g["fEncumberedMoveEffect"] * load), 0.0)
    if load > 1.0:
        walk = 0.0
    athletics = skills[SKILL_ATHLETICS]
    run = walk * (0.01 * athletics * g["fAthleticsRunBonus"] + g["fBaseRunMultiplier"])
    does, fall = WALKS | SWIMS | BIPEDAL, _fall(g, skills[SKILL_ACROBATICS])
    return Stats(walk, run, _swim(g, walk, athletics), 0.0, does, packages(rec), fall)


def creature_stats(world, g: dict[str, float], rec, name: str) -> Stats:
    npdt, flag = rec.first("NPDT"), rec.first("FLAG")
    data = npdt.data if npdt is not None and len(npdt.data) >= 96 else bytes(96)
    flags = _i32(flag.data, 0) & 0xFF if flag is not None and len(flag.data) >= 4 else 0
    speed = _i32(data, 8 + 4 * SPEED)
    load = encumbrance(
        carried_weight(world, rec, name), _i32(data, 8 + 4 * STRENGTH) * CREATURE_CAPACITY
    )
    walk = fly = 0.0
    if load <= 1.0:
        lo, hi = g["fMinWalkSpeedCreature"], g["fMaxWalkSpeedCreature"]
        walk = lo + 0.01 * speed * (hi - lo)
        if flags & FLIES:
            lo, hi = g["fMinFlySpeed"], g["fMaxFlySpeed"]
            fly = (lo + 0.01 * speed * (hi - lo)) * (1.0 - g["fEncumberedMoveEffect"] * load)
    # What a creature has for Athletics, a combat skill, and for Acrobatics, a stealth one
    combat, stealth = _i32(data, 56), _i32(data, 64)
    # Creatures run at their walk (Creature::getRunSpeed)
    swim, fall = _swim(g, walk, combat), _fall(g, stealth)
    return Stats(walk, walk, swim, max(fly, 0.0), flags, packages(rec), fall)

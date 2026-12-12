"""Where OpenMW puts the first-person camera: the eye, for pack/actors.txt.

In first person OpenMW's camera follows the first-person skeleton's
"Camera" node, or else its "Head" (MWRender::Camera::processViewChange),
wherever the animation puts it: standing still, the "idle" group
(CharacterController), which starts at its "start" text key. The skeleton
is scaled by the race's height, the same every way (Npc::adjustScale for
the player in first person), and "Bip01 Neck" turns by three quarters of
the view's pitch about the actor's sideways axis (NpcAnimation's
RotateController), which carries the head forward when looking down. So
this poses the skeleton at the start of "idle" and gives two points in the
player's own frame (x right, y forward, z up, from the feet): the neck
joint and the head. The Wii turns the head about the neck with the pitch.

Which skeleton and animations (MWRender::getActorSkeleton, NpcAnimation::
updateNpcBase): a beast race's base_animkna.1st.nif, a woman's
base_anim_female.1st.nif, else xbase_anim.1st.nif; animations from
xbase_anim.1st.kf, then the skeleton's own .kf if it's another file (a
later source wins for a group it has). Keys are evaluated as OpenMW's
KeyframeController does (components/nifosg/controller.*): linear,
Hermite for quadratic and TCB (TCB tangents as components/nif/nifkey.hpp
makes them), slerp for rotations, separate x, y and z angles; the
controller's own time function (frequency, phase, start, stop, cycle /
reverse / constant). "Bip01", the root OpenMW moves actors by, has its
sideways and forward translation taken out (ResetAccumRootCallback).
"""

from __future__ import annotations

import math
import struct
from bisect import bisect_left
from dataclasses import dataclass, field

from mesh import Transform
from nif import (
    INTERP_CONSTANT,
    INTERP_QUADRATIC,
    INTERP_TCB,
    NifError,
    NifFile,
    read_nif,
)

BASE_KF = "meshes\\xbase_anim.1st.nif"  # Settings: Models xbaseanim1st
SKELETON_MALE = "meshes\\xbase_anim.1st.nif"
SKELETON_FEMALE = "meshes\\base_anim_female.1st.nif"
SKELETON_BEAST = "meshes\\base_animkna.1st.nif"
IDLE = "idle"
EYE_NODES = ("camera", "head")  # Camera::processViewChange's order
NECK_NODE = "bip01 neck"
ACCUM_ROOTS = ("bip01", "root bone")  # Animation::addAnimSource's order
RACE_BEAST = 2  # RADT flags


@dataclass
class PlayerBody:
    """The player's race as far as the camera cares: a fresh character is
    the player record's race and sex (no character generation yet)."""

    race: str = ""
    female: bool = False
    beast: bool = False
    height: float = 1.0


def player_body(world) -> PlayerBody:
    """From the "player" NPC and its race (RADT: height male, female at
    120 and 124; flags at 136)."""
    body = PlayerBody()
    npc = world.get("NPC_", "player") if world is not None else None
    if npc is None:
        return body
    body.race = npc.string("RNAM") or ""
    flags = npc.first("FLAG")
    if flags is not None and len(flags.data) >= 4:
        body.female = bool(struct.unpack_from("<i", flags.data)[0] & 1)
    race = world.get("RACE", body.race) if body.race else None
    radt = race.first("RADT") if race is not None else None
    if radt is not None and len(radt.data) >= 140:
        male_h, female_h = struct.unpack_from("<2f", radt.data, 120)
        body.height = female_h if body.female else male_h
        body.beast = bool(struct.unpack_from("<i", radt.data, 136)[0] & RACE_BEAST)
    return body


def skeleton_files(body: PlayerBody) -> tuple[str, list[str]]:
    """The first-person skeleton, and its animation files in the order
    OpenMW adds them."""
    if body.beast:
        skeleton = SKELETON_BEAST
    elif body.female:
        skeleton = SKELETON_FEMALE
    else:
        skeleton = SKELETON_MALE
    sources = [BASE_KF]
    if skeleton.lower() != BASE_KF.lower():
        sources.append(skeleton)
    return skeleton, [s[:-4] + ".kf" for s in sources]


# --------------------------------------------------------------------------
# Animations (.kf)
# --------------------------------------------------------------------------


@dataclass
class Track:
    """One bone's keyframes, and its controller's time function."""

    data: object
    frequency: float = 1.0
    phase: float = 0.0
    start: float = 0.0
    stop: float = 0.0
    extrapolation: int = 0  # flags & 6: 0 cycle, 2 reverse, 4 constant

    def time(self, value: float) -> float:
        """ControllerFunction::calculate."""
        t = self.frequency * value + self.phase
        if self.start <= t <= self.stop:
            return t
        delta = self.stop - self.start
        if self.extrapolation in (0, 2):
            if delta <= 0:
                return self.start
            cycles = (t - self.start) / delta
            remainder = (cycles - math.floor(cycles)) * delta
            if self.extrapolation == 0 or int(abs(math.floor(cycles))) % 2 == 0:
                return self.start + remainder
            return self.stop - remainder
        return min(max(t, self.start), self.stop)


@dataclass
class Animation:
    """A .kf file: its text keys (time, lowercase text) and its tracks by
    bone (lowercase name)."""

    text_keys: list[tuple[float, str]] = field(default_factory=list)
    tracks: dict[str, Track] = field(default_factory=dict)

    def group(self, name: str) -> tuple[float, float] | None:
        """A group's "start" and "stop" times."""
        start = stop = None
        for time, text in self.text_keys:
            if text == f"{name}: start" and start is None:
                start = time
            elif text == f"{name}: stop" and start is not None and stop is None:
                stop = time
        if start is None:
            return None
        return start, stop if stop is not None else start


def read_animation(nif: NifFile) -> Animation | None:
    """NifOsg's loadKf: the NiSequenceStreamHelper root's text keys (its
    first extra data), then string extra data naming each bone, paired in
    order with its chain of NiKeyframeControllers. None if it has no text
    keys or no tracks (OpenMW skips such a file)."""
    seq = next(
        (
            nif.get(r)
            for r in nif.roots
            if getattr(nif.get(r), "type", "") == "NiSequenceStreamHelper"
        ),
        None,
    )
    if seq is None:
        return None
    extras = []
    link, seen = seq.extra, set()
    while link >= 0 and link not in seen:
        seen.add(link)
        rec = nif.get(link)
        extras.append(rec)
        link = getattr(rec, "next", -1)
    if not extras or extras[0].type != "NiTextKeyExtraData":
        return None
    anim = Animation()
    for time, text in extras[0].keys:
        for line in text.replace("\r", "").split("\n"):
            if line.strip():
                anim.text_keys.append((time, line.strip().lower()))
    ctrl = nif.get(seq.controller)
    for extra in extras[1:]:
        if ctrl is None:
            break
        if extra.type == "NiStringExtraData" and ctrl.type == "NiKeyframeController":
            data = nif.get(ctrl.data)
            if data is not None and data.type == "NiKeyframeData":
                anim.tracks.setdefault(
                    extra.string.lower(),
                    Track(
                        data,
                        ctrl.frequency,
                        ctrl.phase,
                        ctrl.start_time,
                        ctrl.stop_time,
                        ctrl.flags & 6,
                    ),
                )
        ctrl = nif.get(ctrl.next)
    if not anim.text_keys or not anim.tracks:
        return None
    return anim


# --------------------------------------------------------------------------
# Keys (NifOsg::ValueInterpolator)
# --------------------------------------------------------------------------


def _tcb_tangents(keys: list, size: int) -> list[tuple[list, list]]:
    """(in, out) tangents for TCB keys, as nifkey.hpp's generateTCBTangents."""

    def coefficients(key):
        t, c, b = key[1 + size : 4 + size]
        return (
            (1 - t) * (1 - c) * (1 + b),
            (1 - t) * (1 + c) * (1 - b),
            (1 - t) * (1 + c) * (1 + b),
            (1 - t) * (1 - c) * (1 - b),
        )

    def value(key):
        return list(key[1 : 1 + size])

    n = len(keys)
    out = [([0.0] * size, [0.0] * size) for _ in range(n)]
    if n <= 1:
        return out
    for i in (0, n - 1):
        a, b, c, d = coefficients(keys[i])
        other = 1 if i == 0 else n - 2
        lo, hi = (
            (value(keys[0]), value(keys[1])) if i == 0 else (value(keys[other]), value(keys[i]))
        )
        delta = [h - lo_ for h, lo_ in zip(hi, lo)]
        out[i] = ([x * (a + b) * 0.5 for x in delta], [x * (c + d) * 0.5 for x in delta])
    for i in range(1, n - 1):
        prev, key, nxt = keys[i - 1], keys[i], keys[i + 1]
        span = nxt[0] - prev[0]
        if span == 0:
            continue
        a, b, c, d = coefficients(key)
        prev_d = [v - p for v, p in zip(value(key), value(prev))]
        next_d = [n_ - v for n_, v in zip(value(nxt), value(key))]
        before = (key[0] - prev[0]) / span
        after = (nxt[0] - key[0]) / span
        out[i] = (
            [(p * a + q * b) * before for p, q in zip(prev_d, next_d)],
            [(p * c + q * d) * after for p, q in zip(prev_d, next_d)],
        )
    return out


def _times(keymap: dict) -> list[float]:
    """The key map's key times, worked out once (kept in the map: a .kf's
    tracks run through every group, thousands of keys, and a pose looks
    each up many times)."""
    times = keymap.get("_times")
    if times is None:
        times = keymap["_times"] = [k[0] for k in keymap["keys"]]
    return times


def interp(keymap: dict, time: float, size: int) -> list[float] | None:
    """A float or vector key map's value at time (None: no keys)."""
    keys = keymap["keys"]
    if not keys:
        return None
    if time <= keys[0][0]:
        return list(keys[0][1 : 1 + size])
    i = bisect_left(_times(keymap), time)
    if i >= len(keys):
        return list(keys[-1][1 : 1 + size])
    lo, hi = keys[i - 1], keys[i]
    a_val, b_val = lo[1 : 1 + size], hi[1 : 1 + size]
    if hi[0] == lo[0]:
        return list(a_val)
    f = (time - lo[0]) / (hi[0] - lo[0])
    kind = keymap["interpolation"]
    if kind == INTERP_CONSTANT:
        return list(b_val if f > 0.5 else a_val)
    if kind in (INTERP_QUADRATIC, INTERP_TCB):
        if kind == INTERP_QUADRATIC:
            out_tan = lo[1 + 2 * size : 1 + 3 * size]
            in_tan = hi[1 + size : 1 + 2 * size]
        else:
            tangents = keymap.get("_tangents")
            if tangents is None:
                tangents = keymap["_tangents"] = _tcb_tangents(keys, size)
            out_tan, in_tan = tangents[i - 1][1], tangents[i][0]
        f2, f3 = f * f, f * f * f
        b1, b2 = 2 * f3 - 3 * f2 + 1, -2 * f3 + 3 * f2
        b3, b4 = f3 - 2 * f2 + f, f3 - f2
        return [
            a * b1 + b * b2 + o * b3 + n * b4 for a, b, o, n in zip(a_val, b_val, out_tan, in_tan)
        ]
    return [a + (b - a) * f for a, b in zip(a_val, b_val)]


def slerp(f: float, a, b) -> tuple[float, ...]:
    """osg::Quat::slerp, (w, x, y, z)."""
    cos = sum(x * y for x, y in zip(a, b))
    if cos < 0:
        cos, b = -cos, tuple(-x for x in b)
    if 1.0 - cos > 0.00001:
        omega = math.acos(min(cos, 1.0))
        s = math.sin(omega)
        wa, wb = math.sin((1 - f) * omega) / s, math.sin(f * omega) / s
    else:
        wa, wb = 1 - f, f
    return tuple(wa * x + wb * y for x, y in zip(a, b))


def interp_quat(keymap: dict, time: float) -> tuple[float, ...] | None:
    keys = keymap["keys"]
    if not keys:
        return None
    if time <= keys[0][0]:
        return tuple(keys[0][1:5])
    i = bisect_left(_times(keymap), time)
    if i >= len(keys):
        return tuple(keys[-1][1:5])
    lo, hi = keys[i - 1], keys[i]
    if hi[0] == lo[0]:
        return tuple(lo[1:5])
    f = (time - lo[0]) / (hi[0] - lo[0])
    if keymap["interpolation"] == INTERP_CONSTANT:
        return tuple((hi if f > 0.5 else lo)[1:5])
    return slerp(f, lo[1:5], hi[1:5])  # OpenMW: slerp for quadratic and TCB too


def quat_matrix(q) -> tuple[float, ...]:
    """The rotation a (w, x, y, z) key gives, row-major, applied to column
    vectors as the NIF's node matrices are (OpenMW hands the key to
    osg::Matrix::setRotate, which is the transpose for row vectors)."""
    w, x, y, z = q
    n = w * w + x * x + y * y + z * z
    s = 2.0 / n if n > 0 else 0.0
    return (
        1 - s * (y * y + z * z), s * (x * y - w * z), s * (x * z + w * y),
        s * (x * y + w * z), 1 - s * (x * x + z * z), s * (y * z - w * x),
        s * (x * z - w * y), s * (y * z + w * x), 1 - s * (x * x + y * y),
    )  # fmt: skip


def _axis_matrix(axis: int, angle: float) -> tuple[float, ...]:
    c, s = math.cos(angle), math.sin(angle)
    if axis == 0:
        return (1, 0, 0, 0, c, -s, 0, s, c)
    if axis == 1:
        return (c, 0, s, 0, 1, 0, -s, 0, c)
    return (c, -s, 0, s, c, 0, 0, 0, 1)


# KeyframeController::getXYZRotation: osg's product q1 * q2 * q3 turns by
# q1 first, so as column-vector matrices it's M3 M2 M1.
AXIS_ORDERS = {
    0: (0, 1, 2), 1: (0, 2, 1), 2: (1, 2, 0), 3: (1, 0, 2), 4: (2, 0, 1),
    5: (2, 1, 0), 6: (0, 1, 0), 7: (1, 2, 1), 8: (2, 0, 2),
}  # fmt: skip


def xyz_matrix(data, time: float) -> tuple[float, ...]:
    angles = [(interp(m, time, 1) or [0.0])[0] for m in data.xyz_rotations]
    m = Transform()
    for axis in AXIS_ORDERS.get(getattr(data, "axis_order", 0), (0, 1, 2)):
        m = Transform(_axis_matrix(axis, angles[axis])).then(m)
    return m.rotation


def has_xyz(data) -> bool:
    return any(m["keys"] for m in getattr(data, "xyz_rotations", ()))


# --------------------------------------------------------------------------
# Posing the skeleton
# --------------------------------------------------------------------------


def pose(
    nif: NifFile,
    anim: Animation | None,
    time: float,
    ancestors: dict[str, tuple[str, ...]] | None = None,
) -> dict[str, Transform]:
    """Every node's transform in the skeleton's frame at time (the first
    node of each name, lowercase, as OpenMW's node map keeps), with anim's
    tracks over the nodes' own transforms. ancestors, if given, gets each
    of those nodes' ancestors' names, the root first."""
    accum = next((n for n in ACCUM_ROOTS if anim is not None and n in anim.tracks), None)
    found: dict[str, Transform] = {}
    visited: set[int] = set()
    path: list[str] = []

    def local(rec) -> Transform:
        rotation, translation, scale = rec.rotation, rec.translation, rec.scale
        name = getattr(rec, "name", "").lower()
        track = anim.tracks.get(name) if anim is not None else None
        if track is not None:
            t = track.time(time)
            data = track.data
            q = interp_quat(data.rotations, t)
            if q is not None:
                rotation = quat_matrix(q)
            elif has_xyz(data):
                rotation = xyz_matrix(data, t)
            moved = interp(data.translations, t, 3)
            if moved is not None:
                translation = tuple(moved)
            scaled = interp(data.scales, t, 1)
            if scaled is not None:
                scale = scaled[0]
        if name == accum:  # moved as the actor's movement instead
            translation = (0.0, 0.0, translation[2])
        return Transform(rotation, translation, scale)

    def walk(link: int, parent: Transform) -> None:
        rec = nif.get(link)
        if rec is None or rec.index in visited or not hasattr(rec, "translation"):
            return
        visited.add(rec.index)
        world = parent.then(local(rec))
        name = getattr(rec, "name", "").lower()
        if name not in found:
            found[name] = world
            if ancestors is not None:
                ancestors[name] = tuple(path)
        path.append(name)
        for child in getattr(rec, "children", ()):
            walk(child, world)
        path.pop()

    for root in nif.roots:
        walk(root, Transform())
    return found


@dataclass
class Eye:
    """The neck joint and the eye, in the player's frame, already scaled by
    the race's height; and how it was found."""

    neck: tuple[float, float, float]
    head: tuple[float, float, float]
    skeleton: str
    node: str
    animation: str  # the .kf idle came from, or "" (the skeleton as it is)
    idle_range: tuple[float, float] | None = None  # the eye's height over idle
    body: PlayerBody = field(default_factory=PlayerBody)


def _scaled(v, s: float) -> tuple[float, float, float]:
    return (v[0] * s, v[1] * s, v[2] * s)


def first_person_eye(vfs, world) -> Eye | None:
    """The eye as OpenMW's first-person camera has it, standing still. None
    without the skeleton or an eye node in it."""
    body = player_body(world)
    skeleton_name, kf_names = skeleton_files(body)
    try:
        skeleton = read_nif(vfs.read(skeleton_name), skeleton_name)
    except (OSError, KeyError, NifError):
        return None
    # The last source added that has the group plays it.
    idle_anim, idle_name, idle_times = None, "", None
    for kf in kf_names:
        try:
            anim = read_animation(read_nif(vfs.read(kf), kf))
        except (OSError, KeyError, NifError):
            anim = None
        times = anim.group(IDLE) if anim is not None else None
        if times is not None:
            idle_anim, idle_name, idle_times = anim, kf, times
    start = idle_times[0] if idle_times else 0.0
    ancestors: dict[str, tuple[str, ...]] = {}
    nodes = pose(skeleton, idle_anim, start, ancestors)
    eye_node = next((n for n in EYE_NODES if n in nodes), None)
    if eye_node is None:
        return None
    head = nodes[eye_node].translation
    # The neck turns only what's under it: an eye elsewhere stays put.
    neck = nodes[NECK_NODE].translation if NECK_NODE in ancestors[eye_node] else head
    idle_range = None
    if idle_times is not None:
        heights = []
        steps = max(1, int((idle_times[1] - idle_times[0]) * 30))
        for i in range(steps + 1):
            t = idle_times[0] + (idle_times[1] - idle_times[0]) * i / steps
            heights.append(pose(skeleton, idle_anim, t)[eye_node].translation[2] * body.height)
        idle_range = (min(heights), max(heights))
    return Eye(
        _scaled(neck, body.height),
        _scaled(head, body.height),
        skeleton_name,
        eye_node,
        idle_name,
        idle_range,
        body,
    )


def eye_line(eye: Eye | None) -> str | None:
    """pack/actors.txt's "eye" line: the neck, then the eye (x right, y
    forward, z up from the feet)."""
    if eye is None:
        return None
    return "eye " + " ".join(f"{v:.3f}" for v in (*eye.neck, *eye.head))

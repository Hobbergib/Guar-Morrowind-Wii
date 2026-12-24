"""Keyframe animations a model plays by itself (docs/formats.md, ".gmd",
"Animation section"), as OpenMW plays them.

OpenMW's loader (components/nifosg/nifloader.cpp) gives a node's
NiKeyframeController a clock of its own only under an NiBSAnimationNode or
NiBSParticleNode whose flags have AutoPlay (0x20): the rendering simulation
time, which runs while the game isn't paused (FrameTimeSource). Every other
keyframe controller waits for an animation to drive it (an actor's, or an
activator's from its own .kf file), so a model without one stands at rest,
as Guar's do. Vivec's banners, swinging lanterns and some machinery play
this way.

Each controller's time is OpenMW's ControllerFunction: frequency x clock +
phase, kept within [start, stop] by its flags (cycle, reverse or constant).
Its keys are interpolated as OpenMW's ValueInterpolator does: rotations by
spherical interpolation (or a step, for constant keys); translations and
scales straight, by a cubic Hermite curve (quadratic keys, and TCB keys,
whose tangents the converter works out as OpenMW does at load), or a step.
A channel without keys keeps the node's own value (NifOsg::MatrixTransform).

Rotations given as three separate angles (XYZ keys, none in the
Optimization Patch's meshes) are sampled here at 30 a second into ordinary
rotation keys: the Wii then needs one kind of rotation key. A deviation for
the Wii, recorded in docs/status.md.

The Wii poses these nodes as bones (skin.py, scene/skinpose.c): a shape under
an animated node is bound to it with all its weight, as if skinned.

Actors' animations come from .kf files instead: OpenMW's
Animation::addAnimSource maps each of a .kf's controllers to the model's
node of that name, and its CharacterController plays groups of the file's
text keys ("idle: start" to "idle: stop") on the actor's own time. Those
are shared by every actor with the same skeleton (animset.py, which uses
this file's reader and keys); a model names its set, and which of the set's
bones each of its own is.
"""

from __future__ import annotations

import math
import struct
from dataclasses import dataclass

from nif import NifFile

AUTOPLAY = 0x20  # NiBSAnimationNode's AnimFlag_AutoPlay
ACTIVE = 0x08  # NiTimeController::Flag_Active
MODE_MASK = 0x06
MODE_CYCLE, MODE_REVERSE, MODE_CONSTANT = 0, 2, 4

# Key kinds as written (the NIF's numbering, the curved ones as one).
LINEAR = 1
HERMITE = 2  # quadratic keys, and TCB keys with their tangents worked out
CONSTANT = 5

XYZ_SAMPLES_PER_SECOND = 30
MAX_TRACKS = 128  # animated nodes a model may have (ANIMKEYS_MAX_TRACKS, the bones' limit)

ANIM_HEADER = struct.Struct(">HHIII")  # 16 bytes: tracks, flags, their offset, keys' offset, floats
ANIM_SET_REF = struct.Struct(">II")  # 8 bytes, after the header: the set's name, the bone map
ANIM_TRACK = struct.Struct(">HBx4f9f3ff" + "HBxI" * 3)  # 96 bytes
ANIM_HAS_SET = 0x0002  # the header's flags: an actor's, moved by an animation set (animset.py)
NO_BONE = 0xFFFF
CHANNELS = ("rotation", "translation", "scale")
WIDTH = {"rotation": 4, "translation": 3, "scale": 1}  # floats a value takes


@dataclass
class Channel:
    interpolation: int  # LINEAR, HERMITE or CONSTANT (rotations: LINEAR or CONSTANT)
    keys: list[tuple[float, ...]]  # (time, value...), HERMITE: (time, value, in, out)


@dataclass
class Track:
    """One animated node: its controller's timing, its own transform (what a
    channel without keys keeps), and its channels."""

    frequency: float
    phase: float
    start: float
    stop: float
    mode: int  # MODE_CYCLE, MODE_REVERSE or MODE_CONSTANT
    rest_rotation: tuple[float, ...]  # row-major 3x3
    rest_translation: tuple[float, float, float]
    rest_scale: float
    rotation: Channel | None = None
    translation: Channel | None = None
    scale: Channel | None = None

    def period(self) -> float:
        """Clock seconds before the pose repeats (0: it never moves on)."""
        if self.frequency == 0.0 or self.stop <= self.start:
            return 0.0
        span = (self.stop - self.start) / abs(self.frequency)
        return 2.0 * span if self.mode == MODE_REVERSE else span


@dataclass
class Group:
    """An animation group's times in its .kf, as playing it from its start
    meets them (OpenMW's AnimState after Animation::reset and the text keys
    it passes): it runs from start to loop_stop, then from loop_start to
    loop_stop again while it loops, and on to stop when it doesn't."""

    start: float
    stop: float
    loop_start: float
    loop_stop: float


# --------------------------------------------------------------------------
# Finding them
# --------------------------------------------------------------------------


def autoplay_tracks(nif: NifFile) -> dict[int, Track]:
    """Record index -> its track, for every node (or shape) whose keyframe
    controller runs by itself in OpenMW: an active one with keys, at or
    under an AutoPlay NiBSAnimationNode or NiBSParticleNode (the nearest
    such node's flags count). Where a node has several, the last is kept
    whole; OpenMW runs each in turn, so a channel the last has no keys for
    (translation, scale) would keep an earlier one's value. No model of the
    game's or the recommended mods' has two on a node (docs/status.md). The
    root (record 0) isn't animated: its transform isn't drawn."""
    tracks: dict[int, Track] = {}
    seen: set[int] = set()

    def walk(link: int, flags: int) -> None:
        if not 0 <= link < len(nif.records) or link in seen:
            return
        seen.add(link)
        rec = nif.records[link]
        if not hasattr(rec, "flags") or not hasattr(rec, "translation"):
            return
        if rec.type in ("NiBSAnimationNode", "NiBSParticleNode"):
            flags = rec.flags
        if flags & AUTOPLAY and rec.index != 0:
            track = _node_track(nif, rec)
            if track is not None:
                tracks[rec.index] = track
        for child in getattr(rec, "children", ()) or ():
            walk(child, flags)

    for root in nif.roots:
        walk(root, 0)
    return tracks


def _node_track(nif: NifFile, rec) -> Track | None:
    found = None
    ctrl = nif.get(getattr(rec, "controller", -1))
    seen = 0
    while ctrl is not None and seen < 64:
        if ctrl.type == "NiKeyframeController" and ctrl.flags & ACTIVE:
            data = nif.get(ctrl.data) if 0 <= ctrl.data < len(nif.records) else None
            if data is not None and data.type == "NiKeyframeData":
                found = (ctrl, data)
        ctrl = nif.get(ctrl.next) if 0 <= ctrl.next < len(nif.records) else None
        seen += 1
    if found is None:
        return None
    return controller_track(*found, rec)


def controller_track(ctrl, data, rec) -> Track | None:
    """A controller's track on the node rec: its timing, the node's own
    transform, and its keys."""
    track = Track(
        frequency=ctrl.frequency,
        phase=ctrl.phase,
        start=ctrl.start_time,
        stop=ctrl.stop_time,
        mode=ctrl.flags & MODE_MASK,
        rest_rotation=tuple(rec.rotation),
        rest_translation=tuple(rec.translation),
        rest_scale=rec.scale,
        rotation=_rotation_channel(data),
        translation=vector_channel(data.translations, 3),
        scale=vector_channel(data.scales, 1),
    )
    if track.mode not in (MODE_CYCLE, MODE_REVERSE, MODE_CONSTANT):
        track.mode = MODE_CONSTANT  # 6: OpenMW's switch falls to its default
    if track.rotation is None and track.translation is None and track.scale is None:
        return None  # nothing moves: the node stays at rest
    return track


def _rotation_channel(data) -> Channel | None:
    keys = data.rotations["keys"]
    kind = data.rotations["interpolation"]
    if kind == 4:  # XYZ: three float channels, sampled into rotation keys
        return _sampled_xyz(data)
    if not keys:
        return None
    # Quadratic and TCB rotations are spherically interpolated (OpenMW's
    # TODO): only their values count.
    return Channel(CONSTANT if kind == CONSTANT else LINEAR, [tuple(k[:5]) for k in keys])


def vector_channel(key_map: dict, width: int) -> Channel | None:
    keys = key_map["keys"]
    kind = key_map["interpolation"]
    if not keys:
        return None
    if kind == 2:  # quadratic: value, in tangent, out tangent
        return Channel(HERMITE, [tuple(k[: 1 + 3 * width]) for k in keys])
    if kind == 3:  # TCB: tangents from tension, continuity and bias
        return Channel(HERMITE, _tcb_tangents(keys, width))
    return Channel(CONSTANT if kind == CONSTANT else LINEAR, [tuple(k[: 1 + width]) for k in keys])


def _tcb_tangents(keys, width: int) -> list[tuple[float, ...]]:
    """OpenMW's KeyMapT::generateTCBTangents: each key's in and out
    tangents from its neighbours and its tension, continuity and bias."""
    times = [k[0] for k in keys]
    values = [tuple(k[1 : 1 + width]) for k in keys]
    coeff = []
    for k in keys:
        tension, continuity, bias = k[1 + width : 4 + width]
        coeff.append(
            (
                (1 - tension) * (1 - continuity) * (1 + bias),
                (1 - tension) * (1 + continuity) * (1 - bias),
                (1 - tension) * (1 + continuity) * (1 + bias),
                (1 - tension) * (1 - continuity) * (1 - bias),
            )
        )
    zero = (0.0,) * width
    tin, tout = [zero] * len(keys), [zero] * len(keys)

    def sub(a, b):
        return tuple(x - y for x, y in zip(a, b))

    def mul(a, s):
        return tuple(x * s for x in a)

    def add(a, b):
        return tuple(x + y for x, y in zip(a, b))

    n = len(keys)
    if n > 1:
        a, b, c, d = coeff[0]
        delta = sub(values[1], values[0])
        tin[0], tout[0] = mul(delta, (a + b) * 0.5), mul(delta, (c + d) * 0.5)
        for i in range(1, n - 1):
            span = times[i + 1] - times[i - 1]
            if span == 0.0:
                continue
            a, b, c, d = coeff[i]
            prev_delta = sub(values[i], values[i - 1])
            next_delta = sub(values[i + 1], values[i])
            tin[i] = mul(
                add(mul(prev_delta, a), mul(next_delta, b)), (times[i] - times[i - 1]) / span
            )
            tout[i] = mul(
                add(mul(prev_delta, c), mul(next_delta, d)), (times[i + 1] - times[i]) / span
            )
        a, b, c, d = coeff[-1]
        delta = sub(values[-1], values[-2])
        tin[-1], tout[-1] = mul(delta, (a + b) * 0.5), mul(delta, (c + d) * 0.5)
    return [(times[i],) + values[i] + tin[i] + tout[i] for i in range(n)]


def _sampled_xyz(data) -> Channel | None:
    axes = [vector_channel(km, 1) for km in data.xyz_rotations]
    times = [k[0] for ch in axes if ch is not None for k in ch.keys]
    if not times:
        return None
    first, last = min(times), max(times)
    count = max(1, math.ceil((last - first) * XYZ_SAMPLES_PER_SECOND))
    keys = []
    for i in range(count + 1):
        t = first + (last - first) * i / count
        angles = [interpolate(ch, t)[0] if ch is not None else 0.0 for ch in axes]
        keys.append((t,) + _xyz_quaternion(angles, getattr(data, "axis_order", 0)))
    return Channel(LINEAR, keys)


# OpenMW's getXYZRotation: osg quaternions multiplied in this order (osg's
# product applies its left factor first).
AXIS_ORDERS = {
    0: "xyz",
    1: "xzy",
    2: "yzx",
    3: "yxz",
    4: "zxy",
    5: "zyx",
    6: "xyx",
    7: "yzy",
    8: "zxz",
}


def _xyz_quaternion(angles, order: int) -> tuple[float, float, float, float]:
    axis_quat = {}
    for name, angle, axis in zip("xyz", angles, ((1, 0, 0), (0, 1, 0), (0, 0, 1))):
        s = math.sin(angle / 2)
        axis_quat[name] = (math.cos(angle / 2), axis[0] * s, axis[1] * s, axis[2] * s)
    result = (1.0, 0.0, 0.0, 0.0)
    for name in AXIS_ORDERS.get(order, "xyz"):
        result = _hamilton(axis_quat[name], result)  # each later one applied after
    return result


def _hamilton(a, b):
    """The rotation b, then a (column vectors: R(a) R(b))."""
    aw, ax, ay, az = a
    bw, bx, by, bz = b
    return (
        aw * bw - ax * bx - ay * by - az * bz,
        aw * bx + ax * bw + ay * bz - az * by,
        aw * by - ax * bz + ay * bw + az * bx,
        aw * bz + ax * by - ay * bx + az * bw,
    )


# --------------------------------------------------------------------------
# Posing (as scene/animkeys.c does, for the bounds and the preview)
# --------------------------------------------------------------------------


def controller_time(track: Track, clock: float) -> float:
    """OpenMW's ControllerFunction::calculate."""
    time = track.frequency * clock + track.phase
    if track.start <= time <= track.stop:
        return time
    delta = track.stop - track.start
    if track.mode in (MODE_CYCLE, MODE_REVERSE):
        if delta <= 0:
            return track.start
        cycles = (time - track.start) / delta
        remainder = (cycles - math.floor(cycles)) * delta
        if track.mode == MODE_REVERSE and int(abs(math.floor(cycles))) % 2 == 1:
            return track.stop - remainder
        return track.start + remainder
    return min(max(time, track.start), track.stop)


def interpolate(channel: Channel, time: float) -> tuple[float, ...]:
    """OpenMW's ValueInterpolator::interpKey (lower_bound on key times)."""
    keys = channel.keys
    width = (len(keys[0]) - 1) // (3 if channel.interpolation == HERMITE else 1)
    if time <= keys[0][0]:
        return tuple(keys[0][1 : 1 + width])
    lo, hi = 0, len(keys)
    while lo < hi:  # the first key at or after time
        mid = (lo + hi) // 2
        if keys[mid][0] < time:
            lo = mid + 1
        else:
            hi = mid
    if lo == len(keys):
        return tuple(keys[-1][1 : 1 + width])
    a, b = keys[lo - 1], keys[lo]
    if b[0] == a[0]:
        return tuple(a[1 : 1 + width])
    f = (time - a[0]) / (b[0] - a[0])
    va, vb = a[1 : 1 + width], b[1 : 1 + width]
    if channel.interpolation == CONSTANT:
        return tuple(vb if f > 0.5 else va)
    if width == 4:
        return slerp(f, va, vb)
    if channel.interpolation == HERMITE:
        out_a = a[1 + 2 * width : 1 + 3 * width]
        in_b = b[1 + width : 1 + 2 * width]
        f2, f3 = f * f, f * f * f
        b1, b2 = 2 * f3 - 3 * f2 + 1, -2 * f3 + 3 * f2
        b3, b4 = f3 - 2 * f2 + f, f3 - f2
        return tuple(va[i] * b1 + vb[i] * b2 + out_a[i] * b3 + in_b[i] * b4 for i in range(width))
    return tuple(va[i] + (vb[i] - va[i]) * f for i in range(width))


def slerp(t: float, a, b) -> tuple[float, ...]:
    """osg::Quat::slerp: the short way round, straight when nearly equal."""
    cos_omega = sum(x * y for x, y in zip(a, b))
    if cos_omega < 0.0:
        cos_omega, b = -cos_omega, tuple(-x for x in b)
    if 1.0 - cos_omega > 0.00001:
        omega = math.acos(min(cos_omega, 1.0))
        sin_omega = math.sin(omega)
        scale_a, scale_b = math.sin((1.0 - t) * omega) / sin_omega, math.sin(t * omega) / sin_omega
    else:
        scale_a, scale_b = 1.0 - t, t
    return tuple(x * scale_a + y * scale_b for x, y in zip(a, b))


def quaternion_matrix(q) -> tuple[float, ...]:
    """osg::Matrix::setRotate: the rotation of q, of any length (none: zero)."""
    w, x, y, z = q
    length2 = w * w + x * x + y * y + z * z
    if length2 <= 1e-30:
        return (0.0,) * 9
    s = 2.0 / length2
    return (
        1 - s * (y * y + z * z), s * (x * y - w * z), s * (x * z + w * y),
        s * (x * y + w * z), 1 - s * (x * x + z * z), s * (y * z - w * x),
        s * (x * z - w * y), s * (y * z + w * x), 1 - s * (x * x + y * y),
    )  # fmt: skip


def local_matrix(track: Track, clock: float) -> list[float]:
    """The node's transform relative to its parent at this clock, row-major
    3x4: its animated (or own) translation, rotation and scale."""
    time = controller_time(track, clock)
    rotation = (
        quaternion_matrix(interpolate(track.rotation, time))
        if track.rotation
        else track.rest_rotation
    )
    translation = (
        interpolate(track.translation, time) if track.translation else track.rest_translation
    )
    scale = interpolate(track.scale, time)[0] if track.scale else track.rest_scale
    r = rotation
    return [
        r[0] * scale, r[1] * scale, r[2] * scale, translation[0],
        r[3] * scale, r[4] * scale, r[5] * scale, translation[1],
        r[6] * scale, r[7] * scale, r[8] * scale, translation[2],
    ]  # fmt: skip


def bone_locals(section: dict, animation, clock: float) -> list[list[float]]:
    """Every bone's local transform at this clock (a read-back skin
    section, skin.unpack_skin's): its track's where it has one, else its
    own. For skin.envelope_matrices."""
    out = [bone["local"] for bone in section["bones"]]
    for bone, track in animation:
        out[bone] = local_matrix(track, clock)
    return out


# --------------------------------------------------------------------------
# The section
# --------------------------------------------------------------------------


def pack_anim(
    tracks: list[tuple[int, Track]], set_name: str = "", bone_map: list[int] | None = None
) -> bytes:
    """The animation section, big-endian, offsets from its start: (bone,
    track) each; for an actor, its animation set's pack name and which of
    the set's bones each of the model's is (-1: none)."""
    floats: list[float] = []
    entries = bytearray()
    for bone, track in tracks:
        channels = []
        for name in CHANNELS:
            channel = getattr(track, name)
            if channel is None:
                channels += [0, 0, 0]
                continue
            channels += [len(channel.keys), channel.interpolation, len(floats)]
            for key in channel.keys:
                floats.extend(key)
        entries += ANIM_TRACK.pack(
            bone,
            track.mode,
            track.frequency,
            track.phase,
            track.start,
            track.stop,
            *track.rest_rotation,
            *track.rest_translation,
            track.rest_scale,
            *channels,
        )
    head = bytes(ANIM_SET_REF.size) if set_name else b""
    tracks_at = ANIM_HEADER.size + len(head)
    keys_at = tracks_at + len(entries)
    flags = ANIM_HAS_SET if set_name else 0
    out = bytearray(ANIM_HEADER.pack(len(tracks), flags, tracks_at, keys_at, len(floats)))
    out += head
    out += entries
    out += struct.pack(f">{len(floats)}f", *floats)
    if set_name:
        map_at = len(out)
        out += struct.pack(
            f">{len(bone_map or [])}H", *(b if b >= 0 else NO_BONE for b in bone_map or [])
        )
        ANIM_SET_REF.pack_into(out, ANIM_HEADER.size, len(out), map_at)
        out += set_name.encode("latin-1") + b"\0"
    out += bytes(-len(out) % 32)
    return bytes(out)


def unpack_anim(data: bytes) -> list[tuple[int, Track]]:
    """The animation section back: (bone, track) each. ValueError (or
    struct.error) if it's damaged, as scene/animkeys.c checks it."""
    count, _flags, tracks_at, keys_at, float_count = ANIM_HEADER.unpack_from(data)
    if keys_at % 4 or keys_at + 4 * float_count > len(data):
        raise ValueError("the keys are outside the animation section")
    if tracks_at % 4 or tracks_at + ANIM_TRACK.size * count > len(data):
        raise ValueError("the tracks are outside the animation section")
    pool = struct.unpack_from(f">{float_count}f", data, keys_at)
    out = []
    for i in range(count):
        f = ANIM_TRACK.unpack_from(data, tracks_at + ANIM_TRACK.size * i)
        bone, mode = f[0], f[1]
        if mode not in (MODE_CYCLE, MODE_REVERSE, MODE_CONSTANT):
            raise ValueError("a track's mode isn't known")
        track = Track(*f[2:6], mode, tuple(f[6:15]), tuple(f[15:18]), f[18])
        for k, name in enumerate(CHANNELS):
            n, kind, first = f[19 + 3 * k : 22 + 3 * k]
            if n == 0:
                continue
            allowed = (LINEAR, CONSTANT) if name == "rotation" else (LINEAR, HERMITE, CONSTANT)
            if kind not in allowed:
                raise ValueError("a channel's interpolation isn't known")
            stride = 1 + WIDTH[name] * (3 if kind == HERMITE else 1)
            if first + n * stride > float_count:
                raise ValueError("a channel's keys run past the pool")
            keys = [tuple(pool[first + j * stride : first + (j + 1) * stride]) for j in range(n)]
            setattr(track, name, Channel(kind, keys))
        out.append((bone, track))
    return out


def unpack_set_ref(data: bytes, bone_count: int) -> tuple[str, list[int]] | None:
    """The animation section's set, for a model of bone_count bones: its
    pack name, and which of its bones each is (-1: none). None if it has
    none; ValueError (or struct.error) if it's damaged."""
    flags, tracks_at = ANIM_HEADER.unpack_from(data)[1:3]
    if not flags & ANIM_HAS_SET:
        return None
    name_at, map_at = ANIM_SET_REF.unpack_from(data, ANIM_HEADER.size)
    if tracks_at < ANIM_HEADER.size + ANIM_SET_REF.size or map_at % 2:
        raise ValueError("the animation set's place overlaps the tracks")
    bones = struct.unpack_from(f">{bone_count}H", data, map_at)
    name = data[name_at : data.index(b"\0", name_at)].decode("latin-1")
    if not name:
        raise ValueError("the animation set has no name")
    return name, [b if b != NO_BONE else -1 for b in bones]


# --------------------------------------------------------------------------
# Actors: .kf files
# --------------------------------------------------------------------------


@dataclass
class KfFile:
    """A .kf file as NifOsg's loadKf reads it: its text keys, by time (a
    stable sort, as a multimap keeps them), and the controller for each
    bone name (lowercase; the first where a name comes twice)."""

    text_keys: list[tuple[float, str]]
    controllers: dict[str, tuple]  # bone name -> (NiKeyframeController, NiKeyframeData)


def read_kf(nif: NifFile) -> KfFile | None:
    """loadKf: the NiSequenceStreamHelper root's text keys (its first extra
    data), then string extra data naming each bone, paired in order with
    its chain of NiKeyframeControllers (active or not: the game ignores the
    flag). None if it has no text keys or no controllers (addSingleAnimSource
    skips such a file)."""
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
    extras, link, seen = [], seq.extra, set()
    while link >= 0 and link not in seen and nif.get(link) is not None:
        seen.add(link)
        extras.append(nif.get(link))
        link = getattr(extras[-1], "next", -1)
    if not extras or extras[0].type != "NiTextKeyExtraData":
        return None
    keys = []
    for time, text in extras[0].keys:  # extractTextKeys: each line, trimmed, lowercase
        for line in text.replace("\r", "\n").split("\n"):
            if line.strip():
                keys.append((time, line.strip().lower()))
    keys.sort(key=lambda k: k[0])
    controllers: dict[str, tuple] = {}
    ctrl = nif.get(seq.controller)
    for extra in extras[1:]:
        if ctrl is None:
            break
        if extra.type == "NiStringExtraData" and ctrl.type == "NiKeyframeController":
            data = nif.get(ctrl.data)
            if data is not None and data.type == "NiKeyframeData":
                controllers.setdefault(extra.string.lower(), (ctrl, data))
        ctrl = nif.get(ctrl.next)
    if not keys or not controllers:
        return None
    return KfFile(keys, controllers)


def group_times(keys: list[tuple[float, str]], group: str) -> Group | None:
    """Animation::reset for this group, played from its start for ever,
    then the loop keys handleTextKey meets on the way: the group's last
    key ("<group>: ..."), the start and stop keys at or before it (looking
    back), and loop start and stop keys between start and the first loop
    stop. None if the group has no start or stop, or stops before it
    starts."""
    prefix = group + ": "
    ordered = list(reversed(keys))
    end = next((i for i, (_t, s) in enumerate(ordered) if s.startswith(prefix)), None)
    if end is None:
        return None
    start = next((t for t, s in ordered[end:] if s == prefix + "start"), None)
    stop_text = prefix + "stop"  # extra garbage after it is ignored ("Idle3: Stop.")
    stop = next((t for t, s in ordered[end:] if s[: len(stop_text)] == stop_text), None)
    if start is None or stop is None or start > stop:
        return None
    loop_start, loop_stop = start, stop
    for t, s in keys:  # as playing meets them: by time, from the start
        if t < start:
            continue
        if t > loop_stop:
            break
        if s == prefix + "loop start":
            loop_start = t
        elif s == prefix + "loop stop":
            loop_stop = t
    return Group(start, stop, loop_start, loop_stop)


def node_map(nif: NifFile) -> dict[str, int]:
    """Animation::getNodeMap: node name (lowercase) -> record index, the
    first found in the file's tree (NodeMapVisitor)."""
    names: dict[str, int] = {}
    seen: set[int] = set()

    def walk(link: int) -> None:
        rec = nif.get(link) if 0 <= link < len(nif.records) else None
        if rec is None or link in seen or not hasattr(rec, "translation"):
            return
        seen.add(link)
        names.setdefault(rec.name.lower(), rec.index)
        for child in getattr(rec, "children", ()) or ():
            walk(child)

    for root in nif.roots:
        walk(root)
    return names


ACCUM_ROOTS = ("bip01", "root bone")  # addAnimSource's movement roots, bip01 first

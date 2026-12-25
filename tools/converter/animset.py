"""Actors' animations, shared (docs/formats.md, ".gan"): every group an actor
plays (idles, walking, turning), from its .kf files, once for all the
actors with the same skeleton and files.

OpenMW loads each .kf file once and gives every actor its own time in it
(MWRender::Animation, an AnimState a playing group). So does Guar: the pack
has one set for each skeleton and its .kf files, the models name theirs, and
the Wii keeps a time for each actor (scene/animset.c, scene/animplay.c). A
group comes from the last file that has it (Animation::play), whose
controllers then move the bones; a bone that file doesn't move stands as
the skeleton has it.

What a group keeps, on its own clock (0 at its start key):

* its length, and where it loops (Animation::reset and handleTextKey);
* how fast the movement root goes (Animation::getVelocity), which decides
  how fast a walk is played for the speed the actor should have;
* each bone's keys between its start and stop, where the interpolated value
  at either end is a key of its own.

Two things are done here for the Wii, neither to be seen (docs/formats.md):

* Rotations are interpolated straight, not spherically: no sines and
  arccosines for each bone. Keys far apart get spherical ones between
  them, so the two never differ by a tenth of a degree.
* Keys that interpolating their neighbours gives anyway are left out.

Deaths: an actor that starts dead lies in its death's last pose, so those
groups are kept as that one pose (HELD) until actors can die.
"""

from __future__ import annotations

import math
import struct
from dataclasses import dataclass, field

import anim
from nif import NifFile
from skin import mat_mul, matrix_3x4

# What an actor plays that wanders, and what it will to follow or travel.
GROUPS = (
    "idle", "idle2", "idle3", "idle4", "idle5", "idle6", "idle7", "idle8", "idle9",
    "walkforward", "walkback", "walkleft", "walkright", "turnleft", "turnright", "runforward",
    "idleswim", "swimwalkforward", "swimwalkback", "swimwalkleft", "swimwalkright",
    "swimrunforward", "swimturnleft", "swimturnright",
)  # fmt: skip
HELD = ("death1", "swimdeath")  # the dead's: only their last pose

TICKS = 120  # key times are in steps of a 120th of a second (the game's fit)
MAX_TICK = 0xFFFF
ROTATION_ERROR = 0.0005  # radians: 0.03 degrees
ROTATION_STEP = math.radians(20)  # the most between two keys interpolated straight
TRANSLATION_ERROR = 0.005  # units
ROOT_ERROR = 0.0005  # units: the movement root's keys are the actor's speed
SCALE_ERROR = 0.0001

SET_MAGIC = b"GANS"
SET_VERSION = 1
MAX_BONES = 128  # ANIMSET_MAX_BONES in include/scene/animset.h
NO_BONE = 0xFFFF
IDENTITY = (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)
SET_HEADER = struct.Struct(">4sHHHH9I")  # 48 bytes
SET_BONE = struct.Struct(">I9f3ff")  # 56 bytes
SET_GROUP = struct.Struct(">I5fII")  # 32 bytes
SET_TRACK = struct.Struct(">IIHHHH")  # 16 bytes
ROTATION_KEY = struct.Struct(">H4h")  # 10 bytes: tick, w x y z in 32767ths
VECTOR_KEY = struct.Struct(">3fHH")  # 16 bytes: x y z (a scale: in x), tick


@dataclass
class SetBone:
    record: int  # the skeleton file's node
    name: str
    rotation: tuple[float, ...]  # its own transform, for channels without keys
    translation: tuple[float, float, float]
    scale: float


@dataclass
class SetTrack:
    """One bone through one group: (tick, value) keys, none for a channel
    the group leaves as the bone has it."""

    rotations: list[tuple[int, tuple[float, ...]]] = field(default_factory=list)
    translations: list[tuple[int, tuple[float, ...]]] = field(default_factory=list)
    scales: list[tuple[int, tuple[float, ...]]] = field(default_factory=list)


@dataclass
class SetGroup:
    name: str
    start: float  # the .kf's time, for reports
    length: float  # seconds
    loop_start: float  # from the group's start
    loop_stop: float
    velocity: float  # units a second, along the ground
    tracks: list[SetTrack | None]  # one a bone; None: the group doesn't move it


@dataclass
class Path:
    """Where one of the skeleton's nodes goes, in the model's space."""

    places: list[tuple[float, float, float]] = field(default_factory=list)
    stretch: float = 0.0  # the most it's scaled


@dataclass
class AnimSet:
    bones: list[SetBone]
    accum: int  # the movement root's bone, or -1
    groups: list[SetGroup]
    name: str = ""  # its pack name
    paths: dict[int, Path] = field(default_factory=dict)  # node_paths, for the models' bounds

    def by_record(self) -> dict[int, int]:
        """The skeleton's node -> its bone here."""
        return {bone.record: i for i, bone in enumerate(self.bones)}

    def group(self, name: str) -> SetGroup | None:
        return next((g for g in self.groups if g.name == name), None)


def pack_name(skeleton: str, sources) -> str:
    """The pack name of the set for a skeleton (game path) and its .kf
    files: named after both ("anims/xbase_animkna+xargonian_swimkna.gan"),
    leaving out those every actor on that skeleton has."""

    def stem(path: str) -> str:
        path = path.replace("\\", "/").lower()
        path = path[len("meshes/") :] if path.startswith("meshes/") else path
        return path.rsplit(".", 1)[0]

    own = stem(skeleton)
    extra = [stem(s) for s in sources if stem(s) not in (own, "xbase_anim")]
    return "anims/" + "+".join([own] + [e.rsplit("/", 1)[-1] for e in extra]) + ".gan"


# --------------------------------------------------------------------------
# Building one
# --------------------------------------------------------------------------


def build(nif: NifFile, sources: list[anim.KfFile], groups=GROUPS, held=HELD) -> AnimSet | None:
    """The set for an actor's skeleton (or its whole model) and its .kf
    files in OpenMW's order; None if they have none of the groups."""
    nodes = anim.node_map(nif)
    playing = []  # (name, its file, its times, whether only its last pose)
    for name in tuple(groups) + tuple(held):
        found = _playing(sources, name)
        if found is not None:
            playing.append((name, *found, name in held))
    if not playing:
        return None
    records: set[int] = set()
    for _name, kf, _times, _held in playing:
        for bone, (ctrl, data) in kf.controllers.items():
            index = nodes.get(bone)
            if index and anim.controller_track(ctrl, data, nif.records[index]) is not None:
                records.add(index)  # not the root (0): its transform isn't drawn
    order = sorted(records)
    if len(order) > MAX_BONES:
        raise ValueError(f"too many animated bones: {len(order)} (at most {MAX_BONES})")
    bones = []
    for index in order:
        rec = nif.records[index]
        bones.append(
            SetBone(index, rec.name, tuple(rec.rotation), tuple(rec.translation), rec.scale)
        )
    root = movement_root(nodes, sources)
    accum = order.index(nodes[root]) if root is not None and nodes[root] in records else -1

    out = []
    for name, kf, times, last_pose in playing:
        start = times.stop if last_pose else times.start
        by_node = {nodes[b]: c for b, c in kf.controllers.items() if nodes.get(b)}
        tracks: list[SetTrack | None] = []
        for i, index in enumerate(order):
            track = None
            if index in by_node:
                ctrl, data = by_node[index]
                track = anim.controller_track(ctrl, data, nif.records[index])
            if track is None:
                tracks.append(None)
                continue
            tracks.append(_clipped(track, start, times.stop, i == accum))
        out.append(
            SetGroup(
                name,
                start,
                times.stop - start,
                0.0 if last_pose else times.loop_start - start,
                times.stop - start if last_pose else times.loop_stop - start,
                0.0 if last_pose else velocity(sources, root, name),
                tracks,
            )
        )
    return AnimSet(bones, accum, out)


def _playing(sources: list[anim.KfFile], group: str):
    """Animation::play: the last file that has the group, and its times."""
    for kf in reversed(sources):
        times = anim.group_times(kf.text_keys, group)
        if times is not None:
            return kf, times
    return None


def movement_root(nodes: dict[str, int], sources: list[anim.KfFile]) -> str | None:
    """addAnimSource's mAccumRoot: the first file's bip01 (else root bone)
    that the skeleton has too."""
    for kf in sources:
        for name in anim.ACCUM_ROOTS:
            if name in nodes and name in kf.controllers:
                return name
    return None


def velocity(sources: list[anim.KfFile], root: str | None, group: str) -> float:
    """Animation::getVelocity: how fast the group moves its movement root
    along the ground. From the last file with a start key for the group,
    and while that gives no more than 1, from the files before it."""
    if root is None:
        return 0.0
    at = next(
        (
            i
            for i in range(len(sources) - 1, -1, -1)
            if any(text == f"{group}: start" for _t, text in sources[i].text_keys)
        ),
        None,
    )
    if at is None:
        return 0.0
    found = 0.0
    for i in range(at, -1, -1):
        if root in sources[i].controllers:
            found = _root_velocity(sources[i], root, group)
        if found > 1.0:
            break
    return found


def _root_velocity(kf: anim.KfFile, root: str, group: str) -> float:
    """calcAnimVelocity: from the last start (or loop start) key to the last
    loop stop, else the stop; its odd choice where a file has two of a key
    is the game's."""
    start, stop = None, 0.0
    backwards = list(reversed(kf.text_keys))
    for t, text in backwards:
        if text in (f"{group}: start", f"{group}: loop start"):
            start = t
            break
    for t, text in backwards:
        if text == f"{group}: stop":
            stop = t
        elif text == f"{group}: loop stop":
            stop = t
            break
    if start is None or stop <= start:
        return 0.0
    ctrl, data = kf.controllers[root]
    channel = anim.vector_channel(data.translations, 3)
    if channel is None:
        return 0.0
    a, b = anim.interpolate(channel, start), anim.interpolate(channel, stop)
    return math.hypot(b[0] - a[0], b[1] - a[1]) / (stop - start)


def _clipped(track: anim.Track, start: float, stop: float, root: bool) -> SetTrack:
    """A controller's channels between two times of the .kf, as (tick,
    value) keys to interpolate straight."""

    def channel(source: anim.Channel | None, reduce) -> list:
        if source is None:
            return []
        if stop <= start:
            value = anim.interpolate(source, anim.controller_time(track, start))
            return [(0, _unit(value) if len(value) == 4 else value)]
        return reduce(_ticks(_straight(track, source, start, stop), start))

    position_error = ROOT_ERROR if root else TRANSLATION_ERROR
    return SetTrack(
        channel(track.rotation, _reduce_rotations),
        channel(track.translation, lambda keys: _reduce(keys, position_error)),
        channel(track.scale, lambda keys: _reduce(keys, SCALE_ERROR)),
    )


def _straight(track: anim.Track, channel: anim.Channel, start: float, stop: float) -> list:
    """(time, value) keys from start to stop, both included, that give the
    channel when interpolated between (rotations: spherically). A channel
    that isn't made of such keys, or whose controller's time isn't the
    .kf's, is sampled at every tick."""

    def value(t: float):
        return anim.interpolate(channel, anim.controller_time(track, t))

    plain = (
        channel.interpolation == anim.LINEAR
        and track.frequency == 1.0
        and track.phase == 0.0
        and track.start <= start
        and stop <= track.stop
    )
    if plain:
        inside = [(k[0], tuple(k[1:])) for k in channel.keys if start < k[0] < stop]
    else:
        times = [start + i / TICKS for i in range(1, round((stop - start) * TICKS))]
        inside = [(t, value(t)) for t in times]
    return [(start, value(start))] + inside + [(stop, value(stop))]


def _ticks(keys: list, start: float) -> list:
    """The keys' times in ticks from start; of two on one tick, the last."""
    out: list = []
    for t, value in keys:
        tick = round((t - start) * TICKS)
        if tick > MAX_TICK:
            raise ValueError(f"a group is longer than {MAX_TICK // TICKS} s")
        if out and out[-1][0] >= tick:
            out[-1] = (out[-1][0], value)
        else:
            out.append((tick, value))
    return out


def _unit(q) -> tuple[float, ...]:
    """The quaternion's turn (osg::Matrix::setRotate ignores its length); one
    without any turns nothing here (OpenMW's matrix would be all zeros)."""
    length = math.sqrt(sum(x * x for x in q))
    return tuple(x / length for x in q) if length > 1e-15 else (1.0, 0.0, 0.0, 0.0)


def _reduce_rotations(keys: list) -> list:
    """Rotation keys to interpolate straight: unit quaternions, each on the
    side of the one before, spherical ones added where two are far apart,
    and those their neighbours give left out."""
    near: list = []
    for tick, q in keys:
        q = _unit(q)
        if near:
            before, p = near[-1]
            if sum(a * b for a, b in zip(p, q)) < 0.0:
                q = tuple(-x for x in q)
            steps = min(math.ceil(_turn(p, q) / ROTATION_STEP), tick - before)
            for i in range(1, steps):
                at = before + round((tick - before) * i / steps)
                if near[-1][0] < at < tick:
                    near.append((at, anim.slerp((at - before) / (tick - before), p, q)))
        near.append((tick, q))
    return _reduce(near, ROTATION_ERROR, _turn, _straight_turn)


def _turn(p, q) -> float:
    """The angle between two rotations, on the same side."""
    return 4.0 * math.asin(min(1.0, math.dist(p, q) / 2.0))


def _straight_turn(p, q, f: float) -> tuple[float, ...]:
    """What the Wii makes of two rotation keys: straight, then its length
    divided out."""
    return _unit([a + (b - a) * f for a, b in zip(p, q)])


def _between(p, q, f: float) -> tuple[float, ...]:
    return tuple(a + (b - a) * f for a, b in zip(p, q))


def _reduce(keys: list, error: float, distance=math.dist, between=_between) -> list:
    """The keys without those that interpolating the kept ones gives to
    within error. One key when nothing moves."""
    first = keys[0][1]
    if all(distance(first, v) <= error for _t, v in keys):
        return [keys[0]]
    kept = [keys[0]]
    at = 0
    while at < len(keys) - 1:
        reach = at + 1
        while reach < len(keys) - 1:
            (t0, a), (t1, b) = keys[at], keys[reach + 1]
            if any(
                distance(between(a, b, (t - t0) / (t1 - t0)), v) > error
                for t, v in keys[at + 1 : reach + 1]
            ):
                break
            reach += 1
        kept.append(keys[reach])
        at = reach
    return kept


# --------------------------------------------------------------------------
# Posing (as scene/animset.c does, for the bounds, previews and tests)
# --------------------------------------------------------------------------


def _value(keys: list, tick: float, turning: bool = False) -> tuple[float, ...]:
    if tick <= keys[0][0]:
        return keys[0][1]
    for (t0, a), (t1, b) in zip(keys, keys[1:]):
        if tick <= t1:
            f = (tick - t0) / (t1 - t0)
            return _straight_turn(a, b, f) if turning else _between(a, b, f)
    return keys[-1][1]


def bone_local(set_: AnimSet, group: SetGroup, bone: int, time: float) -> list[float]:
    """A set's bone's transform relative to its parent (row-major 3x4), this
    many seconds into the group; the movement root's sideways translation
    is taken out (ResetAccumRootCallback)."""
    rest, track = set_.bones[bone], group.tracks[bone] or SetTrack()
    tick = time * TICKS
    r = (
        anim.quaternion_matrix(_value(track.rotations, tick, True))
        if track.rotations
        else rest.rotation
    )
    t = list(_value(track.translations, tick)) if track.translations else list(rest.translation)
    s = _value(track.scales, tick)[0] if track.scales else rest.scale
    if bone == set_.accum:
        t[0] = t[1] = 0.0
    return [
        r[0] * s, r[1] * s, r[2] * s, t[0],
        r[3] * s, r[4] * s, r[5] * s, t[1],
        r[6] * s, r[7] * s, r[8] * s, t[2],
    ]  # fmt: skip


def bone_locals(section: dict, bone_map: list[int], set_: AnimSet, group: SetGroup, time: float):
    """Every bone's transform for a model using the set (its skin section as
    skin.unpack_skin reads it, and which of the set's bones each is, or
    -1). For skin.envelope_matrices."""
    return [
        bone_local(set_, group, at, time) if at >= 0 else bone["local"]
        for bone, at in zip(section["bones"], bone_map)
    ]


PATH_SAMPLES = 10  # poses a second the nodes' paths are sampled at


def node_paths(nif: NifFile, set_: AnimSet, local_of) -> dict[int, Path]:
    """Every node of the skeleton (by record) through every group: what
    bounds a model that wears it (reach). local_of: a node's own transform
    (mesh.local_transform), for those the set doesn't move."""
    order: list[tuple[int, int]] = []  # (record, its parent's), parents first
    seen: set[int] = set()

    def walk(link: int, parent: int) -> None:
        rec = nif.get(link) if 0 <= link < len(nif.records) else None
        if rec is None or link in seen or not hasattr(rec, "translation"):
            return
        seen.add(link)
        order.append((link, parent))
        for child in getattr(rec, "children", ()) or ():
            walk(child, link)

    for root in nif.roots:
        walk(root, -1)
    moved = set_.by_record()
    still = {r: matrix_3x4(local_of(nif.records[r])) for r, _p in order if r not in moved}
    out = {r: Path() for r, _p in order}
    for group in set_.groups:
        count = math.ceil(group.length * PATH_SAMPLES)
        for i in range(count + 1):
            time = group.length * i / count if count else 0.0
            world: dict[int, list[float]] = {}
            for record, parent in order:
                local = still.get(record) or bone_local(set_, group, moved[record], time)
                m = mat_mul(world[parent], local) if parent >= 0 else local
                world[record] = m
                path = out[record]
                path.places.append((m[3], m[7], m[11]))
                path.stretch = max(path.stretch, math.hypot(m[0], m[4], m[8]))
    return out


def reach(set_: AnimSet, bindings, boxes, center) -> float:
    """How far from center a model moved by the set can reach, at most.
    bindings: (its bone's record, skin-to-bone Transform, the Transform
    after it) each; boxes: (binding, the box of the vertices it moves, as
    stored) each. A bound, not the reach itself: how far a bone gets, and
    how far its vertices are from it, whichever way it then points."""
    corner = [0.0] * len(bindings)
    for binding, (lo, hi) in boxes:
        to_bone = bindings[binding][1]
        for point in (
            (x, y, z) for x in (lo[0], hi[0]) for y in (lo[1], hi[1]) for z in (lo[2], hi[2])
        ):
            corner[binding] = max(corner[binding], math.hypot(*to_bone.apply(point)))
    furthest: dict[tuple, float] = {}
    out = 0.0
    for (record, _to_bone, post), length in zip(bindings, corner):
        path = set_.paths[record]
        key = (record, post)
        if key not in furthest:
            places = path.places
            if post.rotation != IDENTITY or any(post.translation) or post.scale != 1.0:
                places = [post.apply(p) for p in places]
            furthest[key] = max(math.dist(p, center) for p in places)
        out = max(out, furthest[key] + length * path.stretch * abs(post.scale))
    return out


# --------------------------------------------------------------------------
# The file
# --------------------------------------------------------------------------


def pack_set(set_: AnimSet) -> bytes:
    """The .gan file: big-endian, offsets from its start. Tracks with the
    same keys share them."""
    names = bytearray()

    def name_at(name: str) -> int:
        at = len(names)
        names.extend(name.lower().encode("latin-1", "replace") + b"\0")
        return at

    rotation_keys, vector_keys = bytearray(), bytearray()
    shared: dict[tuple[int, bytes], int] = {}

    def keys_at(pool: bytearray, size: int, data: bytes) -> int:
        key = (size, data)
        if key not in shared:
            shared[key] = len(pool) // size
            pool.extend(data)
        return shared[key]

    bones = [
        SET_BONE.pack(name_at(b.name), *b.rotation, *b.translation, b.scale) for b in set_.bones
    ]
    groups, tracks = [], bytearray()
    for g in set_.groups:
        groups.append(
            SET_GROUP.pack(
                name_at(g.name),
                g.length,
                g.loop_start,
                g.loop_stop,
                g.velocity,
                g.start,
                len(tracks) // SET_TRACK.size,
                0,
            )
        )
        for track in g.tracks:
            t = track or SetTrack()
            turns = b"".join(
                ROTATION_KEY.pack(tick, *(round(x * 32767) for x in q)) for tick, q in t.rotations
            )
            moves = b"".join(VECTOR_KEY.pack(*v, tick, 0) for tick, v in t.translations)
            moves += b"".join(VECTOR_KEY.pack(v[0], 0.0, 0.0, tick, 0) for tick, v in t.scales)
            tracks += SET_TRACK.pack(
                keys_at(rotation_keys, ROTATION_KEY.size, turns) if turns else 0,
                keys_at(vector_keys, VECTOR_KEY.size, moves) if moves else 0,
                len(t.rotations),
                len(t.translations),
                len(t.scales),
                0,
            )
    out = bytearray(SET_HEADER.size)
    offsets = []
    for part in (b"".join(bones), b"".join(groups), tracks, vector_keys, rotation_keys, names):
        out += bytes(-len(out) % 4)
        offsets.append(len(out))
        out += part
    out += bytes(-len(out) % 32)
    out[: SET_HEADER.size] = SET_HEADER.pack(
        SET_MAGIC,
        SET_VERSION,
        len(set_.bones),
        len(set_.groups),
        set_.accum if set_.accum >= 0 else NO_BONE,
        *offsets,
        len(vector_keys) // VECTOR_KEY.size,
        len(rotation_keys) // ROTATION_KEY.size,
        len(names),
    )
    return bytes(out)


def unpack_set(data: bytes) -> AnimSet:
    """The file back (its bones' records unknown: -1), for tests and
    reports; ValueError (or struct.error) if it's damaged, checked as
    scene/animset.c checks it."""
    magic, version, n_bones, n_groups, accum, *rest = SET_HEADER.unpack_from(data)
    if magic != SET_MAGIC or version != SET_VERSION:
        raise ValueError("not an animation set this version reads")
    bones_at, groups_at, tracks_at, vectors_at, rotations_at, names_at = rest[:6]
    n_vectors, n_rotations, names_size = rest[6:]
    for at, count, item in (
        (bones_at, n_bones, SET_BONE.size),
        (groups_at, n_groups, SET_GROUP.size),
        (tracks_at, n_groups * n_bones, SET_TRACK.size),
        (vectors_at, n_vectors, VECTOR_KEY.size),
        (rotations_at, n_rotations, ROTATION_KEY.size),
        (names_at, names_size, 1),
    ):
        if at % 4 or at + count * item > len(data):
            raise ValueError("an array is outside the file")
    if n_bones > MAX_BONES or (accum != NO_BONE and accum >= n_bones):
        raise ValueError("too many bones, or the movement root isn't one")

    def name(at: int) -> str:
        if at >= names_size:
            raise ValueError("a name is outside the names")
        end = data.index(b"\0", names_at + at)
        return data[names_at + at : end].decode("latin-1")

    def keys(packer, start: int, total: int, first: int, count: int, value) -> list:
        if first + count > total:
            raise ValueError("a track's keys run past the end")
        out = [
            value(packer.unpack_from(data, start + packer.size * (first + i))) for i in range(count)
        ]
        if any(b[0] <= a[0] for a, b in zip(out, out[1:])):
            raise ValueError("a track's keys are out of order")
        return out

    bones = []
    for i in range(n_bones):
        at, *f = SET_BONE.unpack_from(data, bones_at + SET_BONE.size * i)
        bones.append(SetBone(-1, name(at), tuple(f[:9]), tuple(f[9:12]), f[12]))
    groups = []
    for i in range(n_groups):
        at, length, loop_start, loop_stop, speed, start, first, _ = SET_GROUP.unpack_from(
            data, groups_at + SET_GROUP.size * i
        )
        if not 0.0 <= loop_start <= loop_stop <= length or first != i * n_bones:
            raise ValueError("a group's times or tracks don't fit")
        tracks: list[SetTrack | None] = []
        for b in range(n_bones):
            r, v, turns, moves, scales, _ = SET_TRACK.unpack_from(
                data, tracks_at + SET_TRACK.size * (first + b)
            )
            track = SetTrack(
                keys(
                    ROTATION_KEY, rotations_at, n_rotations, r, turns,
                    lambda k: (k[0], tuple(x / 32767 for x in k[1:])),
                ),
                keys(VECTOR_KEY, vectors_at, n_vectors, v, moves, lambda k: (k[3], tuple(k[:3]))),
                keys(
                    VECTOR_KEY, vectors_at, n_vectors, v + moves, scales, lambda k: (k[3], (k[0],))
                ),
            )  # fmt: skip
            tracks.append(track if turns or moves or scales else None)
        groups.append(SetGroup(name(at), start, length, loop_start, loop_stop, speed, tracks))
    return AnimSet(bones, accum if accum != NO_BONE else -1, groups)

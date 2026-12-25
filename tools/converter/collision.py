"""Collision for the pack: the triangles the player bumps into, per model.

Which triangles collide follows OpenMW's loader
(components/nifbullet/bulletnifloader.cpp), so the same things block the
way they do there:

* A model with a RootCollisionNode (a child of a root node; anywhere below
  it with an "RCN" string on the root) collides with that node's shapes
  only. These are usually simple shapes made for collision, and they're
  never drawn. An empty RootCollisionNode means "the camera only": the
  player walks through.
* A model without one collides with all of its shapes, hidden ones and
  all.
* A root string starting with "NC" (no collision, or "NCC": the camera
  only) leaves the model without collision for the player.
* "MRK" on the root: shapes named "Tri EditorMarker..." are left out.
* AvoidNode shapes are left out (OpenMW keeps them for AI to steer round).
* An NiCollisionSwitch with collision off leaves its children out.
* Switch nodes collide with their first child only.

The triangles go into the model's .gmd as a collision section
(docs/formats.md): positions as 16-bit integers around their own center,
triangles as 16-bit indices, and a bounding volume tree of boxes so the
Wii only tests the triangles near the player, in the order OpenMW's Bullet
meets them (bvhorder.py).

Not yet: animated collision (doors that swing, platforms that move) stays
in its rest pose, and models with nothing to draw but collision aren't in
the pack.
"""

from __future__ import annotations

import math
import struct
from dataclasses import dataclass, field

import bvhorder
from mesh import IDENTITY, MeshError, Transform, node_transform, shape_triangles
from nif import NifFile, Record

GEOMETRY_TYPES = {"NiTriShape", "NiTriStrips"}
COLLISION_ACTIVE = 0x0020  # NiCollisionSwitch: collision on (OpenMW's Flag_ActiveCollision)
LEAF_TRIANGLES = 8  # at most this many triangles in a tree leaf
LIMIT = 0xFFFF  # vertices, triangles and tree nodes are counted in 16 bits

# Section header: quantization center (3f), scale (f), bounding sphere center
# (3f) and radius (f), counts (vertices, triangles, nodes, flags: 4H), then
# offsets of the vertices, triangles and nodes from the section's start (3I)
# and a reserved word: 60 bytes, padded to 64.
SECTION_HEADER = struct.Struct(">3ff3ff4H4I")
SECTION_HEADER_SIZE = 64
NODE = struct.Struct(">3h3hHH")  # box min, max; a, b: 16 bytes


@dataclass
class CollisionMesh:
    vertices: list[tuple[float, float, float]] = field(default_factory=list)
    triangles: list[tuple[int, int, int]] = field(default_factory=list)
    shapes: list = field(default_factory=list)  # each shape's triangles, as a tree (bvhorder.py)
    why_none: str = ""  # when there's none: "no collision marker (NC)", ...
    skipped: dict[str, int] = field(default_factory=dict)

    def skip(self, reason: str) -> None:
        self.skipped[reason] = self.skipped.get(reason, 0) + 1


def _root_strings(nif: NifFile, rec: Record) -> list[str]:
    out = []
    extra = nif.get(getattr(rec, "extra", -1))
    seen = 0
    while extra is not None and seen < 64:
        if extra.type == "NiStringExtraData":
            out.append(extra.string)
        extra = nif.get(extra.next)
        seen += 1
    return out


def _find_root_collision_node(nif: NifFile, rec: Record, recursive: bool) -> Record | None:
    """As OpenMW's NiNode::findRootCollisionNode: the last child first."""
    for link in reversed(getattr(rec, "children", ())):
        child = nif.get(link)
        if child is None:
            continue
        if child.type == "RootCollisionNode":
            return child
        if recursive and hasattr(child, "children"):
            found = _find_root_collision_node(nif, child, recursive)
            if found is not None:
                return found
    return None


def collision_mesh(nif: NifFile) -> CollisionMesh:
    """The model's collision triangles in its own space (the space its .gmd
    is drawn in: the root node's own transform left out, as for drawing)."""
    mesh = CollisionMesh()
    visited: set[int] = set()

    def walk(link, parent: Transform, generate: bool, collision_node, tri_markers) -> None:
        rec = nif.get(link)
        if rec is None or rec.index in visited:
            return
        visited.add(rec.index)
        if not hasattr(rec, "flags") or not hasattr(rec, "translation"):
            return
        if rec.index == 0 and hasattr(rec, "children") and rec.name.lower() != "bip01":
            world = parent  # as mesh.flatten_model: the root's transform isn't drawn either
        else:
            world = parent.then(node_transform(rec))
        if rec.type == "NiCollisionSwitch" and not rec.flags & COLLISION_ACTIVE:
            mesh.skip("collision switched off")
            return
        if rec.type == "RootCollisionNode" and rec is collision_node:
            generate = True
        if rec.type == "AvoidNode":
            mesh.skip("avoid node (for AI)")
            return
        if generate and rec.type in GEOMETRY_TYPES:
            name = rec.name.lower()
            data = nif.get(rec.data)
            if tri_markers and name.startswith("tri editormarker"):
                mesh.skip("editor marker")
            elif data is None or data.type not in ("NiTriShapeData", "NiTriStripsData"):
                mesh.skip("no geometry data")
            elif not data.vertices:
                mesh.skip("no vertices")
            else:
                v = [tuple(data.vertices[i : i + 3]) for i in range(0, len(data.vertices), 3)]
                base, first = len(mesh.vertices), len(mesh.triangles)
                tris = list(shape_triangles(data))
                mesh.vertices.extend(world.apply(p) for p in v)
                mesh.triangles.extend((base + a, base + b, base + c) for a, b, c in tris)
                # OpenMW gives each shape a Bullet mesh of its own, in its
                # own space.
                tree = bvhorder.bullet_tree([tuple(v[i] for i in t) for t in tris])
                if tree is not None:
                    mesh.shapes.append(bvhorder.renumber(tree, lambda i, first=first: first + i))
        children = getattr(rec, "children", ())
        if rec.type in ("NiSwitchNode", "NiFltAnimationNode"):
            children = children[:1]
        for child in children:
            walk(child, world, generate, collision_node, tri_markers)

    for root_link in nif.roots:
        root = nif.get(root_link)
        if root is None:
            continue
        strings = _root_strings(nif, root)
        if any(s.upper().startswith("NC") for s in strings):
            return CollisionMesh(why_none="no collision marker (NC)")
        tri_markers = "MRK" in strings
        node = None
        if hasattr(root, "children"):
            node = _find_root_collision_node(nif, root, "RCN" in strings)
        if node is not None and not node.children:
            return CollisionMesh(why_none="empty RootCollisionNode (the camera only)")
        walk(root_link, Transform(IDENTITY), node is None, node, tri_markers)
    if not mesh.triangles:
        mesh.why_none = mesh.why_none or "no shapes"
    return mesh


@dataclass
class QuantizedMesh:
    center: tuple[float, float, float]
    scale: float
    sphere_center: tuple[float, float, float]
    sphere_radius: float
    vertices: list[tuple[int, int, int]]
    triangles: list[tuple[int, int, int]]
    shapes: list = field(default_factory=list)  # each shape's triangles, as a tree
    nodes: list[tuple] = field(default_factory=list)  # (min3, max3, a, b)


def quantize(mesh: CollisionMesh) -> QuantizedMesh:
    """Positions to 16-bit steps around the mesh's center, welded, with
    triangles that collapse dropped."""
    vs = mesh.vertices
    lo = [min(p[k] for p in vs) for k in range(3)]
    hi = [max(p[k] for p in vs) for k in range(3)]
    center = tuple((lo[k] + hi[k]) / 2 for k in range(3))
    extent = max(max(hi[k] - center[k], center[k] - lo[k]) for k in range(3))
    scale = extent / 32767 if extent > 0 else 1.0
    index: dict[tuple, int] = {}
    vertices: list[tuple[int, int, int]] = []
    remap = []
    for p in vs:
        q = tuple(max(-32767, min(32767, round((p[k] - center[k]) / scale))) for k in range(3))
        if q not in index:
            index[q] = len(vertices)
            vertices.append(q)
        remap.append(index[q])
    triangles = []
    seen = set()
    kept: dict[int, int] = {}  # each triangle's new number
    for i, (a, b, c) in enumerate(mesh.triangles):
        t = (remap[a], remap[b], remap[c])
        if len(set(t)) < 3:
            continue
        key = tuple(sorted(t))
        if key in seen:
            continue  # the same triangle twice (both faces count as one: collision is two-sided)
        seen.add(key)
        kept[i] = len(triangles)
        triangles.append(t)
    used = [vertices[i] for t in triangles for i in t]
    sphere_center = center
    radius = max((math.dist(center, p) for p in vs), default=0.0)
    if used:
        radius = max(math.dist((0, 0, 0), (q[0] * scale, q[1] * scale, q[2] * scale)) for q in used)
    shapes = [bvhorder.renumber(shape, kept.get) for shape in mesh.shapes]
    return QuantizedMesh(
        center,
        scale,
        sphere_center,
        radius,
        vertices,
        triangles,
        [shape for shape in shapes if shape is not None],
    )


def build_tree(q: QuantizedMesh) -> None:
    """A bounding volume tree over the triangles, depth first: an inner
    node's first child follows it and `a` is its second child; a leaf has
    `b` triangles starting at `a`. The triangles are reordered to match, so
    walking the tree gives them in this order: a shape's as Bullet's own tree
    gives them (bvhorder.py), as OpenMW's Bullet keeps the last of two
    triangles a body meets at once. The shapes themselves are put together
    by where they are (Bullet's order between shapes isn't followed)."""
    tris = q.triangles
    boxes = []
    for t in tris:
        pts = [q.vertices[i] for i in t]
        boxes.append(
            (
                tuple(min(p[k] for p in pts) for k in range(3)),
                tuple(max(p[k] for p in pts) for k in range(3)),
            )
        )
    order: list[int] = []
    nodes: list[list] = []

    def bounds(items):
        lo = tuple(min(boxes[i][0][k] for i in items) for k in range(3))
        hi = tuple(max(boxes[i][1][k] for i in items) for k in range(3))
        return lo, hi

    def join(shapes: list) -> object:
        """One tree of the shapes' trees, split at the median along the
        longest side of their middles' box."""
        if len(shapes) == 1:
            return shapes[0][1]
        span = [max(c[k] for c, _ in shapes) - min(c[k] for c, _ in shapes) for k in range(3)]
        axis = span.index(max(span))
        shapes = sorted(shapes, key=lambda s: s[0][axis])
        half = len(shapes) // 2
        return join(shapes[:half]), join(shapes[half:])

    def build(tree) -> int:
        """Adds tree's nodes; returns the first one's number."""
        items = bvhorder.leaves(tree)
        at = len(nodes)
        nodes.append([*bounds(items), 0, 0])
        if len(items) <= LEAF_TRIANGLES:
            nodes[at][2] = len(order)
            nodes[at][3] = len(items)
            order.extend(items)
            return at
        build(tree[0])
        nodes[at][2] = build(tree[1])  # the second child; b stays 0: inner node
        return at

    shapes = []
    for shape in q.shapes:
        lo, hi = bounds(bvhorder.leaves(shape))
        shapes.append((tuple(lo[k] + hi[k] for k in range(3)), shape))
    if shapes:
        build(join(shapes))
    q.triangles = [tris[i] for i in order]
    q.nodes = [tuple(n) for n in nodes]


def _pad(out: bytearray, to: int) -> None:
    out += bytes(-len(out) % to)


def collision_section(mesh: CollisionMesh) -> bytes:
    """The .gmd's collision section, or b"" when the model has none."""
    if not mesh.triangles:
        return b""
    q = quantize(mesh)
    if not q.triangles:
        return b""
    build_tree(q)
    if max(len(q.vertices), len(q.triangles), len(q.nodes)) > LIMIT:
        raise MeshError(
            f"collision too big for 16-bit counts: {len(q.vertices)} vertices, "
            f"{len(q.triangles)} triangles"
        )
    out = bytearray(SECTION_HEADER_SIZE)
    vertices_at = len(out)
    for v in q.vertices:
        out += struct.pack(">3h", *v)
    _pad(out, 4)
    triangles_at = len(out)
    for t in q.triangles:
        out += struct.pack(">3H", *t)
    _pad(out, 4)
    nodes_at = len(out)
    for lo, hi, a, b in q.nodes:
        out += NODE.pack(*lo, *hi, a, b)
    _pad(out, 32)
    out[: SECTION_HEADER.size] = SECTION_HEADER.pack(
        *q.center,
        q.scale,
        *q.sphere_center,
        q.sphere_radius,
        len(q.vertices),
        len(q.triangles),
        len(q.nodes),
        0,
        vertices_at,
        triangles_at,
        nodes_at,
        0,
    )
    return bytes(out)


def read_collision_section(data: bytes, offset: int) -> dict:
    """Reads a collision section back (for tests and reports): positions in
    model space, triangles, and the tree."""
    f = SECTION_HEADER.unpack_from(data, offset)
    center, scale = f[0:3], f[3]
    nv, nt, nn = f[8:11]
    va, ta, na = (offset + x for x in f[12:15])
    verts = [
        tuple(
            center[k] + scale * c for k, c in enumerate(struct.unpack_from(">3h", data, va + 6 * i))
        )
        for i in range(nv)
    ]
    tris = [struct.unpack_from(">3H", data, ta + 6 * i) for i in range(nt)]
    nodes = [NODE.unpack_from(data, na + NODE.size * i) for i in range(nn)]
    return {
        "center": center,
        "scale": scale,
        "sphere": (f[4:7], f[7]),
        "vertices": verts,
        "triangles": tris,
        "nodes": nodes,
    }


def attach_collision(model, nif: NifFile) -> dict:
    """Works out the model's collision and puts its section in the model
    (mesh.GxModel.collision). Returns what happened, for reports: the
    triangles kept, the section's size, and why there's none if so. A model
    whose collision doesn't fit the format keeps its drawing without it."""
    mesh = collision_mesh(nif)
    try:
        model.collision = collision_section(mesh)
    except MeshError as e:
        model.collision = b""
        return {"triangles": 0, "bytes": 0, "none": f"too big ({e})"}
    if not model.collision:
        return {"triangles": 0, "bytes": 0, "none": mesh.why_none or "no triangles"}
    triangles = SECTION_HEADER.unpack_from(model.collision)[9]
    return {"triangles": triangles, "bytes": len(model.collision), "none": ""}


PLAYER_MODEL = "meshes\\base_anim.nif"  # the skeleton OpenMW gives NPCs (and the player)
ACTORS_NAME = "pack/actors.txt"


def actor_box(nif: NifFile) -> tuple[tuple[float, float, float], tuple[float, float, float]] | None:
    """An actor's collision box, as OpenMW's BulletNifLoader::findBoundingBox
    finds it: the first node named "Bounding Box" (any case), whose bounds
    must be a box with every half extent above 0. Returns (half extents,
    center), or None (none, or not a usable box: OpenMW warns then)."""
    visited: set[int] = set()

    def walk(link):
        rec = nif.get(link)
        if rec is None or rec.index in visited:
            return None, False
        visited.add(rec.index)
        if getattr(rec, "name", "").lower() == "bounding box":
            bounds = getattr(rec, "bounds", None)
            if bounds and bounds.get("type") == "box" and all(e > 0 for e in bounds["extents"]):
                return (tuple(bounds["extents"]), tuple(bounds["center"])), True
            return None, True  # found, but not a usable box
        for child in getattr(rec, "children", ()):
            box, found = walk(child)
            if found:
                return box, True
        return None, False

    for root in nif.roots:
        box, found = walk(root)
        if found:
            return box
    return None


# The game settings OpenMW moves actors by (apps/openmw/mwclass/npc.cpp,
# mwmechanics/character.cpp), with Morrowind.esm's values for content that
# doesn't have them.
MOVEMENT_GMSTS = {
    "fMinWalkSpeed": 100.0,
    "fMaxWalkSpeed": 200.0,
    "fBaseRunMultiplier": 1.75,
    "fAthleticsRunBonus": 1.0,
    "fJumpAcrobaticsBase": 128.0,
    "fJumpAcroMultiplier": 4.0,
    "fJumpEncumbranceBase": 0.5,
    "fJumpEncumbranceMultiplier": 1.0,
    "fJumpRunMultiplier": 1.0,
    "fJumpMoveBase": 0.5,
    "fJumpMoveMult": 0.5,
    "fFatigueBase": 1.25,
    "fFatigueMult": 0.5,
}
# And those the AI uses (mwmechanics/aiwander.cpp, World::isSwimming,
# World::getMaxActivationDistance, Actors::updateGreetingState).
AI_GMSTS = {
    "fGreetDistanceReset": 512.0,
    "fIdleChanceMultiplier": 0.75,
    "fSwimHeightScale": 0.9,
    "iGreetDistanceMultiplier": 6.0,
    "iGreetDuration": 4.0,
    "iMaxActivateDist": 192.0,
}


def movement_gmsts(world) -> dict[str, float]:
    """MOVEMENT_GMSTS and AI_GMSTS as the load order has them (a float's
    FLTV, a whole number's INTV)."""
    out = MOVEMENT_GMSTS | AI_GMSTS
    for name in out:
        rec = world.get("GMST", name) if world is not None else None
        for tag, fmt in (("FLTV", "<f"), ("INTV", "<i")):
            sub = rec.first(tag) if rec is not None else None
            if sub is not None and len(sub.data) >= 4:
                out[name] = float(struct.unpack_from(fmt, sub.data)[0])
    return out


def actors_list(player_box, gmsts: dict[str, float] | None = None, eye: str | None = None) -> bytes:
    """pack/actors.txt: "player" and the box's half extents (x, y, z), if
    there's a box; the first-person eye's line (firstperson.eye_line), if
    any; then "gmst", a movement setting's name, and its value."""
    lines = []
    if player_box is not None:
        (hx, hy, hz), _center = player_box
        lines.append(f"player {hx:.3f} {hy:.3f} {hz:.3f}")
    if eye:
        lines.append(eye)
    for name, value in (gmsts or {}).items():
        lines.append(f"gmst {name} {value:.6g}")
    return "".join(line + "\n" for line in lines).encode("ascii")

"""Reads Morrowind's NIF model files (NetImmerse 4.0.0.2).

A NIF file is a list of records (nodes, shapes, vertex data, materials,
textures, animation controllers) that refer to each other by index, plus the
indices of the root records. Morrowind uses one version, 4.0.0.2, so this
reader handles only that and rejects anything else.

The record layouts are ported from OpenMW's components/nif (GPL-3), keeping
only the 4.0.0.2 code paths. Every record type that OpenMW reads for
Morrowind is read in full, so a file that parses has been understood byte for
byte: after the roots, the file must end exactly.

Records come back as Record objects with the type name, index, and fields as
attributes. Links to other records are indices (-1 for none); NifFile.get()
follows them. Big arrays are flat tuples: vertices are (x0, y0, z0, x1, ...).

File structure:

    "NetImmerse File Format, Version 4.0.0.2\\n"
    u32 version (0x04000002), u32 record count
    records, each starting with its type name as a string
    u32 root count, i32 root indices

All little-endian. Strings are a u32 length and the bytes. Booleans are 32
bits in this version. Link lists are a u32 count and i32 indices.
"""

from __future__ import annotations

import struct
from typing import Callable

NIF_HEADER = b"NetImmerse File Format, Version 4.0.0.2\n"
NIF_VERSION = 0x04000002

# Sanity limit for counts, so a corrupt file fails fast instead of trying to
# allocate billions of items.
MAX_COUNT = 1 << 24


class NifError(Exception):
    pass


class Record:
    """One record. Fields are set by the readers below."""

    def __init__(self, type_name: str, index: int) -> None:
        self.type = type_name
        self.index = index

    def __repr__(self) -> str:
        name = getattr(self, "name", "")
        return f"<{self.type} {self.index}{' ' + repr(name) if name else ''}>"


class NifFile:
    def __init__(self, records: list[Record], roots: list[int]) -> None:
        self.records = records
        self.roots = roots

    def get(self, link: int) -> Record | None:
        """The record a link points to, or None for an empty link."""
        if link < 0:
            return None
        return self.records[link]


# --------------------------------------------------------------------------
# Low-level reading
# --------------------------------------------------------------------------


class Reader:
    def __init__(self, data: bytes) -> None:
        self.data = data
        self.pos = 0

    def _unpack(self, fmt: str, size: int) -> tuple:
        if self.pos + size > len(self.data):
            raise NifError(f"unexpected end of file at offset {self.pos}")
        values = struct.unpack_from(fmt, self.data, self.pos)
        self.pos += size
        return values

    def u8(self) -> int:
        return self._unpack("<B", 1)[0]

    def u16(self) -> int:
        return self._unpack("<H", 2)[0]

    def u32(self) -> int:
        return self._unpack("<I", 4)[0]

    def i32(self) -> int:
        return self._unpack("<i", 4)[0]

    def f32(self) -> float:
        return self._unpack("<f", 4)[0]

    def bool(self) -> bool:
        return self.i32() != 0

    def count(self, n: int) -> int:
        if n > MAX_COUNT:
            raise NifError(f"implausible count {n} at offset {self.pos}")
        return n

    def floats(self, n: int) -> tuple[float, ...]:
        n = self.count(n)
        return self._unpack(f"<{n}f", 4 * n)

    def u16s(self, n: int) -> tuple[int, ...]:
        n = self.count(n)
        return self._unpack(f"<{n}H", 2 * n)

    def u32s(self, n: int) -> tuple[int, ...]:
        n = self.count(n)
        return self._unpack(f"<{n}I", 4 * n)

    def bytes(self, n: int) -> bytes:
        n = self.count(n)
        if self.pos + n > len(self.data):
            raise NifError(f"unexpected end of file at offset {self.pos}")
        out = self.data[self.pos : self.pos + n]
        self.pos += n
        return out

    def skip(self, n: int) -> None:
        self.bytes(n)

    def string(self) -> str:
        # Morrowind's strings are Windows-1252; latin-1 maps every byte.
        return self.bytes(self.u32()).decode("latin-1")

    def link(self) -> int:
        return self.i32()

    def links(self) -> tuple[int, ...]:
        n = self.count(self.u32())
        return self._unpack(f"<{n}i", 4 * n)

    def vec2(self) -> tuple[float, ...]:
        return self.floats(2)

    def vec3(self) -> tuple[float, ...]:
        return self.floats(3)

    def vec4(self) -> tuple[float, ...]:
        return self.floats(4)

    def mat3(self) -> tuple[float, ...]:
        return self.floats(9)


# --------------------------------------------------------------------------
# Base types
# --------------------------------------------------------------------------


def read_object_net(r: Reader, rec: Record) -> None:
    rec.name = r.string()
    rec.extra = r.link()
    rec.controller = r.link()


def read_bounding_volume(r: Reader) -> dict:
    kind = r.u32()
    if kind == 0xFFFFFFFF:  # base: nothing
        return {"type": "base"}
    if kind == 0:
        return {"type": "sphere", "center": r.vec3(), "radius": r.f32()}
    if kind == 1:
        return {"type": "box", "center": r.vec3(), "axes": r.mat3(), "extents": r.vec3()}
    if kind == 2:
        return {
            "type": "capsule",
            "center": r.vec3(),
            "axis": r.vec3(),
            "extent": r.f32(),
            "radius": r.f32(),
        }
    if kind == 3:
        return {
            "type": "lozenge",
            "radius": r.f32(),
            "center": r.vec3(),
            "axis0": r.vec3(),
            "axis1": r.vec3(),
        }
    if kind == 4:
        return {"type": "union", "children": [read_bounding_volume(r) for _ in range(r.u32())]}
    if kind == 5:
        return {"type": "halfspace", "plane": r.vec4()}
    raise NifError(f"unknown bounding volume type {kind}")


def read_av_object(r: Reader, rec: Record) -> None:
    read_object_net(r, rec)
    rec.flags = r.u16()
    rec.translation = r.vec3()
    rec.rotation = r.mat3()  # row-major
    rec.scale = r.f32()
    rec.velocity = r.vec3()
    rec.properties = r.links()
    rec.bounds = read_bounding_volume(r) if r.bool() else None


# --------------------------------------------------------------------------
# Nodes
# --------------------------------------------------------------------------


def read_node(r: Reader, rec: Record) -> None:
    read_av_object(r, rec)
    rec.children = r.links()
    rec.effects = r.links()


def read_switch_node(r: Reader, rec: Record) -> None:
    read_node(r, rec)
    rec.initial_index = r.u32()


def read_lod_node(r: Reader, rec: Record) -> None:
    read_switch_node(r, rec)
    rec.lod_center = r.vec3()
    rec.lod_levels = [r.vec2() for _ in range(r.count(r.u32()))]  # (min, max) range


def read_flt_animation_node(r: Reader, rec: Record) -> None:
    read_switch_node(r, rec)
    rec.duration = r.f32()


def read_sort_adjust_node(r: Reader, rec: Record) -> None:
    read_node(r, rec)
    rec.mode = r.u32()
    rec.sub_sorter = r.link()


def read_camera(r: Reader, rec: Record) -> None:
    read_av_object(r, rec)
    rec.frustum = r.floats(6)  # left, right, top, bottom, near, far
    rec.viewport = r.floats(4)
    rec.lod_adjust = r.f32()
    rec.scene = r.link()
    r.skip(4)


# --------------------------------------------------------------------------
# Geometry
# --------------------------------------------------------------------------


def read_geometry(r: Reader, rec: Record) -> None:
    read_av_object(r, rec)
    rec.data = r.link()
    rec.skin = r.link()


def read_geometry_data(r: Reader, rec: Record) -> None:
    n = rec.num_vertices = r.u16()
    rec.vertices = r.floats(3 * n) if r.bool() else ()
    rec.normals = r.floats(3 * n) if r.bool() else ()
    rec.bound_center = r.vec3()
    rec.bound_radius = r.f32()
    rec.colors = r.floats(4 * n) if r.bool() else ()  # RGBA, 0 to 1
    # In 4.0.0.2 this field is the number of UV sets.
    num_uv_sets = r.u16()
    if not r.bool():
        num_uv_sets = 0
    rec.uv_sets = [r.floats(2 * n) for _ in range(num_uv_sets)]


def read_tri_shape_data(r: Reader, rec: Record) -> None:
    read_geometry_data(r, rec)
    rec.num_triangles = r.u16()
    rec.triangles = r.u16s(r.u32())  # three vertex indices per triangle
    # Match groups list vertices that share a position (for normals); unused.
    rec.match_groups = [r.u16s(r.u16()) for _ in range(r.u16())]


def read_tri_strips_data(r: Reader, rec: Record) -> None:
    read_geometry_data(r, rec)
    rec.num_triangles = r.u16()
    lengths = r.u16s(r.u16())
    rec.strips = [r.u16s(n) for n in lengths]


def read_lines_data(r: Reader, rec: Record) -> None:
    read_geometry_data(r, rec)
    rec.lines = r.bytes(rec.num_vertices)  # per vertex: connects to the next


def read_particles_data(r: Reader, rec: Record) -> None:
    read_geometry_data(r, rec)
    rec.num_particles = r.u16()
    rec.particle_radius = r.f32()
    rec.active_count = r.u16()
    rec.sizes = r.floats(rec.num_vertices) if r.bool() else ()


def read_rotating_particles_data(r: Reader, rec: Record) -> None:
    read_particles_data(r, rec)
    rec.rotations = r.floats(4 * rec.num_vertices) if r.bool() else ()


# --------------------------------------------------------------------------
# Properties (materials and render state)
# --------------------------------------------------------------------------


def read_flags_property(r: Reader, rec: Record) -> None:
    read_object_net(r, rec)
    rec.flags = r.u16()


def read_texturing_property(r: Reader, rec: Record) -> None:
    read_flags_property(r, rec)
    rec.apply_mode = r.u32()
    # Slots: base, dark, detail, gloss, glow, bump, decal 0...
    rec.textures = []
    for i in range(r.count(r.u32())):
        if not r.bool():
            rec.textures.append(None)
            continue
        rec.textures.append(
            {"source": r.link(), "clamp": r.u32(), "filter": r.u32(), "uv_set": r.u32()}
        )
        r.skip(4)  # PS2 filtering settings
        r.skip(2)  # unknown
        if i == 5:  # bump map
            rec.env_map_luma_bias = r.vec2()
            rec.bump_map_matrix = r.vec4()


def read_alpha_property(r: Reader, rec: Record) -> None:
    read_flags_property(r, rec)
    rec.threshold = r.u8()


def read_fog_property(r: Reader, rec: Record) -> None:
    read_flags_property(r, rec)
    rec.depth = r.f32()
    rec.color = r.vec3()


def read_material_property(r: Reader, rec: Record) -> None:
    read_flags_property(r, rec)
    rec.ambient = r.vec3()
    rec.diffuse = r.vec3()
    rec.specular = r.vec3()
    rec.emissive = r.vec3()
    rec.glossiness = r.f32()
    rec.alpha = r.f32()


def read_stencil_property(r: Reader, rec: Record) -> None:
    read_flags_property(r, rec)
    rec.enabled = r.u8()
    rec.function = r.u32()
    rec.reference = r.u32()
    rec.mask = r.u32()
    rec.fail_action = r.u32()
    rec.z_fail_action = r.u32()
    rec.pass_action = r.u32()
    rec.draw_mode = r.u32()


def read_vertex_color_property(r: Reader, rec: Record) -> None:
    read_flags_property(r, rec)
    rec.vertex_mode = r.u32()
    rec.lighting_mode = r.u32()


# --------------------------------------------------------------------------
# Textures
# --------------------------------------------------------------------------


def read_source_texture(r: Reader, rec: Record) -> None:
    read_object_net(r, rec)
    rec.external = r.u8() != 0
    has_data = False if rec.external else r.u8() != 0
    rec.filename = r.string() if rec.external else ""
    rec.pixel_data = r.link() if has_data else -1
    rec.pixel_layout = r.u32()
    rec.mipmaps = r.u32()
    rec.alpha_format = r.u32()
    rec.is_static = r.u8()


def read_pixel_data(r: Reader, rec: Record) -> None:
    rec.format = r.u32()
    rec.color_masks = r.u32s(4)
    rec.bits_per_pixel = r.u32()
    rec.compare_bits = r.u32s(2)
    rec.palette = r.link()
    num_mipmaps = r.count(r.u32())
    rec.bytes_per_pixel = r.u32()
    rec.mipmaps = [r.u32s(3) for _ in range(num_mipmaps)]  # width, height, offset
    rec.pixels = r.bytes(r.u32())


def read_palette(r: Reader, rec: Record) -> None:
    rec.use_alpha = r.u8() != 0
    rec.colors = r.u32s(r.u32())


# --------------------------------------------------------------------------
# Extra data
# --------------------------------------------------------------------------


def read_extra(r: Reader, rec: Record) -> None:
    rec.next = r.link()
    rec.record_size = r.u32()


def read_extra_data(r: Reader, rec: Record) -> None:
    read_extra(r, rec)
    rec.bytes = r.bytes(rec.record_size)


def read_string_extra_data(r: Reader, rec: Record) -> None:
    read_extra(r, rec)
    rec.string = r.string()


def read_text_key_extra_data(r: Reader, rec: Record) -> None:
    read_extra(r, rec)
    rec.keys = [(r.f32(), r.string()) for _ in range(r.count(r.u32()))]


def read_vert_weights_extra_data(r: Reader, rec: Record) -> None:
    read_extra(r, rec)
    r.skip(4 * r.u16())


# --------------------------------------------------------------------------
# Controllers
# --------------------------------------------------------------------------


def read_time_controller(r: Reader, rec: Record) -> None:
    rec.next = r.link()
    rec.flags = r.u16()
    rec.frequency = r.f32()
    rec.phase = r.f32()
    rec.start_time = r.f32()
    rec.stop_time = r.f32()
    rec.target = r.link()


def read_data_controller(r: Reader, rec: Record) -> None:
    read_time_controller(r, rec)
    rec.data = r.link()


def read_uv_controller(r: Reader, rec: Record) -> None:
    read_time_controller(r, rec)
    rec.uv_set = r.u16()
    rec.data = r.link()


def read_path_controller(r: Reader, rec: Record) -> None:
    read_time_controller(r, rec)
    rec.bank_direction = r.i32()
    rec.max_bank_angle = r.f32()
    rec.smoothing = r.f32()
    rec.follow_axis = r.u16()
    rec.path_data = r.link()
    rec.percent_data = r.link()


def read_look_at_controller(r: Reader, rec: Record) -> None:
    read_time_controller(r, rec)
    rec.look_at = r.link()


def read_geom_morpher_controller(r: Reader, rec: Record) -> None:
    read_data_controller(r, rec)
    rec.always_active = r.u8() != 0


def read_flip_controller(r: Reader, rec: Record) -> None:
    read_time_controller(r, rec)
    rec.texture_slot = r.u32()
    rec.flip_start_time = r.f32()
    rec.delta = r.f32()
    rec.sources = r.links()


def read_particle_system_controller(r: Reader, rec: Record) -> None:
    read_time_controller(r, rec)
    rec.speed, rec.speed_variation = r.floats(2)
    rec.declination, rec.declination_variation = r.floats(2)
    rec.planar_angle, rec.planar_angle_variation = r.floats(2)
    rec.initial_normal = r.vec3()
    rec.initial_color = r.vec4()
    rec.initial_size = r.f32()
    rec.emit_start_time = r.f32()
    rec.emit_stop_time = r.f32()
    rec.reset = r.u8() != 0
    rec.birth_rate = r.f32()
    rec.lifetime = r.f32()
    rec.lifetime_variation = r.f32()
    rec.emit_flags = r.u16()
    rec.emitter_dimensions = r.vec3()
    rec.emitter = r.link()
    rec.num_spawn_generations = r.u16()
    rec.percentage_spawned = r.f32()
    rec.spawn_multiplier = r.u16()
    rec.spawn_speed_chaos = r.f32()
    rec.spawn_direction_chaos = r.f32()
    num_particles = r.count(r.u16())
    rec.num_valid = r.u16()
    # Per particle: velocity, rotation axis, age, lifespan, last update,
    # spawn generation, code.
    rec.particles = [r._unpack("<9f2H", 40) for _ in range(num_particles)]
    r.skip(4)  # emitter modifier link, unused
    rec.modifier = r.link()
    rec.collider = r.link()
    rec.static_target_bound = r.u8()


# --------------------------------------------------------------------------
# Animation data
# --------------------------------------------------------------------------

INTERP_LINEAR = 1
INTERP_QUADRATIC = 2
INTERP_TCB = 3
INTERP_XYZ = 4
INTERP_CONSTANT = 5


def read_key_map(r: Reader, size: int, quaternion: bool = False, morph: bool = False) -> dict:
    """A list of animation keys. size: floats per value (1 for floats, 3 for
    positions, 4 for colors and quaternions). Each key is a tuple: time,
    value, then tangents or TCB parameters depending on the interpolation."""
    count = r.count(r.u32())
    if count == 0 and not morph:
        return {"interpolation": 0, "keys": []}
    interpolation = r.u32()
    if interpolation in (INTERP_LINEAR, INTERP_CONSTANT):
        per_key = 1 + size
    elif interpolation == INTERP_QUADRATIC:
        per_key = 1 + size if quaternion else 1 + 3 * size  # value, in, out
    elif interpolation == INTERP_TCB:
        per_key = 1 + size + 3  # tension, continuity, bias
    elif interpolation == INTERP_XYZ:
        # The keys follow as three separate float key maps (see
        # read_keyframe_data).
        per_key = 0
    elif count:
        raise NifError(f"unknown key interpolation type {interpolation}")
    else:
        per_key = 0
    keys = []
    if per_key:
        flat = r.floats(per_key * count)
        keys = [flat[i : i + per_key] for i in range(0, len(flat), per_key)]
    return {"interpolation": interpolation, "keys": keys}


def read_keyframe_data(r: Reader, rec: Record) -> None:
    rec.rotations = read_key_map(r, 4, quaternion=True)
    if rec.rotations["interpolation"] == INTERP_XYZ:
        rec.axis_order = r.u32()
        rec.xyz_rotations = [read_key_map(r, 1) for _ in range(3)]
    rec.translations = read_key_map(r, 3)
    rec.scales = read_key_map(r, 1)


def read_float_data(r: Reader, rec: Record) -> None:
    rec.keys = read_key_map(r, 1)


def read_pos_data(r: Reader, rec: Record) -> None:
    rec.keys = read_key_map(r, 3)


def read_color_data(r: Reader, rec: Record) -> None:
    rec.keys = read_key_map(r, 4)


def read_uv_data(r: Reader, rec: Record) -> None:
    rec.keys = [read_key_map(r, 1) for _ in range(4)]  # u offset, v offset, u tiling, v tiling


def read_vis_data(r: Reader, rec: Record) -> None:
    rec.keys = [r._unpack("<fB", 5) for _ in range(r.count(r.u32()))]


def read_morph_data(r: Reader, rec: Record) -> None:
    num_morphs = r.count(r.u32())
    num_vertices = r.u32()
    rec.relative_targets = r.u8()
    rec.morphs = []
    for _ in range(num_morphs):
        keys = read_key_map(r, 1, morph=True)
        rec.morphs.append({"keys": keys, "vertices": r.floats(3 * num_vertices)})


# --------------------------------------------------------------------------
# Skinning
# --------------------------------------------------------------------------


def read_skin_data(r: Reader, rec: Record) -> None:
    rec.rotation = r.mat3()
    rec.translation = r.vec3()
    rec.scale = r.f32()
    num_bones = r.count(r.u32())
    rec.partition = r.link()
    rec.bones = []
    for _ in range(num_bones):
        bone = {
            "rotation": r.mat3(),
            "translation": r.vec3(),
            "scale": r.f32(),
            "bound_sphere": r.vec4(),
        }
        n = r.count(r.u16())
        flat = r._unpack("<" + "Hf" * n, 6 * n)
        bone["weights"] = [flat[i : i + 2] for i in range(0, len(flat), 2)]  # (vertex, weight)
        rec.bones.append(bone)


def read_skin_instance(r: Reader, rec: Record) -> None:
    rec.data = r.link()
    rec.root = r.link()
    rec.bones = r.links()


# --------------------------------------------------------------------------
# Effects (lights and projected textures)
# --------------------------------------------------------------------------


def read_dynamic_effect(r: Reader, rec: Record) -> None:
    read_av_object(r, rec)
    r.skip(4 * r.u32())  # affected nodes


def read_light(r: Reader, rec: Record) -> None:
    read_dynamic_effect(r, rec)
    rec.dimmer = r.f32()
    rec.ambient = r.vec3()
    rec.diffuse = r.vec3()
    rec.specular = r.vec3()


def read_point_light(r: Reader, rec: Record) -> None:
    read_light(r, rec)
    rec.attenuation = r.floats(3)  # constant, linear, quadratic


def read_spot_light(r: Reader, rec: Record) -> None:
    read_point_light(r, rec)
    rec.outer_angle = r.f32()
    rec.exponent = r.f32()


def read_texture_effect(r: Reader, rec: Record) -> None:
    read_dynamic_effect(r, rec)
    rec.projection_rotation = r.mat3()
    rec.projection_position = r.vec3()
    rec.filter = r.u32()
    rec.clamp = r.u32()
    rec.texture_type = r.u32()
    rec.coord_gen = r.u32()
    rec.texture = r.link()
    rec.enable_clip_plane = r.u8()
    rec.clip_plane = r.vec4()
    r.skip(4)  # PS2 settings
    r.skip(2)  # unknown


# --------------------------------------------------------------------------
# Particle modifiers
# --------------------------------------------------------------------------


def read_particle_modifier(r: Reader, rec: Record) -> None:
    rec.next = r.link()
    rec.controller = r.link()


def read_particle_grow_fade(r: Reader, rec: Record) -> None:
    read_particle_modifier(r, rec)
    rec.grow_time = r.f32()
    rec.fade_time = r.f32()


def read_particle_color_modifier(r: Reader, rec: Record) -> None:
    read_particle_modifier(r, rec)
    rec.data = r.link()


def read_gravity(r: Reader, rec: Record) -> None:
    read_particle_modifier(r, rec)
    rec.decay = r.f32()
    rec.force = r.f32()
    rec.force_type = r.u32()
    rec.position = r.vec3()
    rec.direction = r.vec3()


def read_particle_bomb(r: Reader, rec: Record) -> None:
    read_particle_modifier(r, rec)
    rec.range, rec.duration, rec.strength, rec.start_time = r.floats(4)
    rec.decay_type = r.u32()
    rec.symmetry_type = r.u32()
    rec.position = r.vec3()
    rec.direction = r.vec3()


def read_particle_collider(r: Reader, rec: Record) -> None:
    read_particle_modifier(r, rec)
    rec.bounce = r.f32()


def read_planar_collider(r: Reader, rec: Record) -> None:
    read_particle_collider(r, rec)
    rec.extents = r.vec2()
    rec.position = r.vec3()
    rec.x_vector = r.vec3()
    rec.y_vector = r.vec3()
    rec.plane_normal = r.vec3()
    rec.plane_distance = r.f32()


def read_spherical_collider(r: Reader, rec: Record) -> None:
    read_particle_collider(r, rec)
    rec.radius = r.f32()
    rec.center = r.vec3()


def read_particle_rotation(r: Reader, rec: Record) -> None:
    read_particle_modifier(r, rec)
    rec.random_initial_axis = r.u8()
    rec.initial_axis = r.vec3()
    rec.rotation_speed = r.f32()


def read_nothing(r: Reader, rec: Record) -> None:
    pass


# Every record type OpenMW reads for Morrowind.
READERS: dict[str, Callable[[Reader, Record], None]] = {
    # nodes
    "NiNode": read_node,
    "AvoidNode": read_node,
    "NiBillboardNode": read_node,
    "NiBSAnimationNode": read_node,
    "NiBSParticleNode": read_node,
    "NiCollisionSwitch": read_node,
    "RootCollisionNode": read_node,
    "NiSwitchNode": read_switch_node,
    "NiLODNode": read_lod_node,
    "NiFltAnimationNode": read_flt_animation_node,
    "NiSortAdjustNode": read_sort_adjust_node,
    "NiCamera": read_camera,
    # geometry
    "NiTriShape": read_geometry,
    "NiTriStrips": read_geometry,
    "NiLines": read_geometry,
    "NiParticles": read_geometry,
    "NiAutoNormalParticles": read_geometry,
    "NiRotatingParticles": read_geometry,
    "NiTriShapeData": read_tri_shape_data,
    "NiTriStripsData": read_tri_strips_data,
    "NiLinesData": read_lines_data,
    "NiParticlesData": read_particles_data,
    "NiAutoNormalParticlesData": read_particles_data,
    "NiRotatingParticlesData": read_rotating_particles_data,
    # properties
    "NiTexturingProperty": read_texturing_property,
    "NiAlphaProperty": read_alpha_property,
    "NiDitherProperty": read_flags_property,
    "NiShadeProperty": read_flags_property,
    "NiSpecularProperty": read_flags_property,
    "NiWireframeProperty": read_flags_property,
    "NiZBufferProperty": read_flags_property,
    "NiFogProperty": read_fog_property,
    "NiMaterialProperty": read_material_property,
    "NiStencilProperty": read_stencil_property,
    "NiVertexColorProperty": read_vertex_color_property,
    # textures
    "NiSourceTexture": read_source_texture,
    "NiPixelData": read_pixel_data,
    "NiPalette": read_palette,
    # extra data
    "NiExtraData": read_extra_data,
    "NiStringExtraData": read_string_extra_data,
    "NiTextKeyExtraData": read_text_key_extra_data,
    "NiVertWeightsExtraData": read_vert_weights_extra_data,
    # controllers
    "NiKeyframeController": read_data_controller,
    "NiVisController": read_data_controller,
    "NiAlphaController": read_data_controller,
    "NiRollController": read_data_controller,
    "NiMaterialColorController": read_data_controller,
    "NiLightColorController": read_data_controller,
    "NiUVController": read_uv_controller,
    "NiPathController": read_path_controller,
    "NiLookAtController": read_look_at_controller,
    "NiGeomMorpherController": read_geom_morpher_controller,
    "NiFlipController": read_flip_controller,
    "NiParticleSystemController": read_particle_system_controller,
    "NiBSPArrayController": read_particle_system_controller,
    # animation data
    "NiKeyframeData": read_keyframe_data,
    "NiFloatData": read_float_data,
    "NiPosData": read_pos_data,
    "NiColorData": read_color_data,
    "NiUVData": read_uv_data,
    "NiVisData": read_vis_data,
    "NiMorphData": read_morph_data,
    # skinning
    "NiSkinData": read_skin_data,
    "NiSkinInstance": read_skin_instance,
    # effects
    "NiAmbientLight": read_light,
    "NiDirectionalLight": read_light,
    "NiPointLight": read_point_light,
    "NiSpotLight": read_spot_light,
    "NiTextureEffect": read_texture_effect,
    # particle modifiers
    "NiParticleGrowFade": read_particle_grow_fade,
    "NiParticleColorModifier": read_particle_color_modifier,
    "NiGravity": read_gravity,
    "NiParticleBomb": read_particle_bomb,
    "NiPlanarCollider": read_planar_collider,
    "NiSphericalCollider": read_spherical_collider,
    "NiParticleRotation": read_particle_rotation,
    # others
    "NiSequenceStreamHelper": read_object_net,
    "NiAlphaAccumulator": read_nothing,
    "NiClusterAccumulator": read_nothing,
}


# --------------------------------------------------------------------------
# Files
# --------------------------------------------------------------------------


def read_nif(data: bytes, name: str = "") -> NifFile:
    """Parses a whole NIF file. Raises NifError (naming the file, and the
    record when one fails) if anything doesn't match."""
    where = f"{name}: " if name else ""
    if not data.startswith(NIF_HEADER):
        line = data[:64].split(b"\n", 1)[0].decode("latin-1", "replace")
        raise NifError(f"{where}not a Morrowind NIF file (header {line!r})")
    r = Reader(data)
    r.pos = len(NIF_HEADER)
    rec: Record | None = None
    try:
        version = r.u32()
        if version != NIF_VERSION:
            raise NifError(f"version {version:#010x}, expected {NIF_VERSION:#010x}")
        num_records = r.count(r.u32())
        records: list[Record] = []
        for i in range(num_records):
            start = r.pos
            type_name = r.string()
            reader = READERS.get(type_name)
            if reader is None:
                raise NifError(f"record {i} at offset {start}: unknown type {type_name!r}")
            rec = Record(type_name, i)
            reader(r, rec)
            records.append(rec)
            rec = None
        roots = list(r.links())
        if r.pos != len(data):
            raise NifError(f"{len(data) - r.pos} bytes left over after the roots")
    except NifError as e:
        context = f"in {rec.type} (record {rec.index}): " if rec is not None else ""
        raise NifError(f"{where}{context}{e}") from None

    nif = NifFile(records, roots)
    _check_links(nif, where)
    return nif


# Fields that hold links, checked to point at real records.
_LINK_FIELDS = (
    "extra controller data skin next target emitter modifier collider partition root "
    "pixel_data palette scene sub_sorter look_at path_data percent_data texture"
).split()
_LINK_LIST_FIELDS = ("children", "effects", "properties", "bones", "sources")


def _check_links(nif: NifFile, where: str) -> None:
    n = len(nif.records)

    def check(rec: Record, field: str, link: int) -> None:
        if not -1 <= link < n:
            raise NifError(
                f"{where}{rec.type} (record {rec.index}): {field} link {link} is invalid"
            )

    for rec in nif.records:
        for field in _LINK_FIELDS:
            link = getattr(rec, field, None)
            if isinstance(link, int):
                check(rec, field, link)
        for field in _LINK_LIST_FIELDS:
            links = getattr(rec, field, None)
            if isinstance(links, tuple):
                for link in links:
                    check(rec, field, link)
        for texture in getattr(rec, "textures", None) or ():
            if texture is not None:
                check(rec, "texture source", texture["source"])
    for link in nif.roots:
        if not 0 <= link < n:
            raise NifError(f"{where}root link {link} is invalid")


# --------------------------------------------------------------------------
# Summaries
# --------------------------------------------------------------------------

GEOMETRY_DATA_TYPES = ("NiTriShapeData", "NiTriStripsData")


def triangle_count(rec: Record) -> int:
    """Triangles in a NiTriShapeData or NiTriStripsData record."""
    if rec.type == "NiTriShapeData":
        return len(rec.triangles) // 3
    return sum(max(0, len(strip) - 2) for strip in rec.strips)


def texture_names(nif: NifFile) -> list[str]:
    """Every external texture file a model names, in record order."""
    return [rec.filename for rec in nif.records if rec.type == "NiSourceTexture" and rec.external]


def describe_tree(nif: NifFile) -> list[str]:
    """The scene graph as indented lines, for 'mesh info'."""
    lines: list[str] = []
    seen: set[int] = set()

    def describe(rec: Record) -> str:
        text = rec.type
        if getattr(rec, "name", ""):
            text += f" {rec.name!r}"
        data = nif.get(getattr(rec, "data", -1)) if hasattr(rec, "skin") else None
        if data is not None and data.type in GEOMETRY_DATA_TYPES:
            text += f": {data.num_vertices} vertices, {triangle_count(data)} triangles"
            if data.uv_sets:
                text += f", {len(data.uv_sets)} UV set{'s' if len(data.uv_sets) > 1 else ''}"
            if data.colors:
                text += ", vertex colors"
        if getattr(rec, "skin", -1) >= 0:
            text += ", skinned"
        if getattr(rec, "flags", 0) & 1 and hasattr(rec, "translation"):
            text += ", hidden"
        for link in getattr(rec, "properties", ()):
            prop = nif.get(link)
            if prop is None:
                continue
            if prop.type == "NiTexturingProperty" and prop.textures and prop.textures[0]:
                source = nif.get(prop.textures[0]["source"])
                if source is not None and source.external:
                    text += f", texture {source.filename}"
            elif prop.type == "NiAlphaProperty":
                text += f", alpha flags {prop.flags:#06x}"
        if getattr(rec, "controller", -1) >= 0:
            controller = nif.get(rec.controller)
            names = []
            while controller is not None and len(names) < 8:
                names.append(controller.type)
                controller = nif.get(controller.next)
            text += f" [{', '.join(names)}]"
        return text

    def walk(link: int, depth: int) -> None:
        rec = nif.get(link)
        if rec is None:
            return
        if rec.index in seen:
            lines.append("  " * depth + f"(record {rec.index} again)")
            return
        seen.add(rec.index)
        lines.append("  " * depth + describe(rec))
        for child in getattr(rec, "children", ()):
            walk(child, depth + 1)

    for root in nif.roots:
        walk(root, 0)
    return lines

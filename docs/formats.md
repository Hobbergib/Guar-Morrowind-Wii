# Guar file formats

Files the converter writes and the engine reads. All numbers are **big-endian**, the Wii's native byte order, so the engine can use them without swapping. Every file starts with a four-letter magic word and a version number, so readers can reject files from other versions.

## `.gtx`: texture

Written by `guarconv texture convert` (`tools/converter/texture.py`).

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Magic `GTEX` |
| 4 | 2 | Version: 1 |
| 6 | 1 | GX texture format: `GX_TF_CMPR` (0x0E), `GX_TF_RGB5A3` (0x05), or `GX_TF_RGB565` (0x04) |
| 7 | 1 | Number of mipmap levels (1 = no mipmaps) |
| 8 | 2 | Width of level 0, in texels |
| 10 | 2 | Height of level 0, in texels |
| 12 | 4 | Size of the texel data in bytes |
| 16 | 1 | Flags: bit 0 = has transparent texels (so draw with alpha test or blending) |
| 17 | 15 | Reserved, zero |
| 32 | … | Texel data |

The header is 32 bytes. If the file is loaded into a 32-byte-aligned buffer, the texel data lands 32-byte aligned too, which GX requires.

The texel data is exactly what GX reads:

- Levels are stored largest first and follow each other directly, down to the last level the file has.
- Each level is split into tiles, stored row by row: 8×8 texels for CMPR, 4×4 for RGB5A3 and RGB565. Every tile is 32 bytes, and each level is padded to whole tiles. The size of the data matches libogc's `GX_GetTexBufferSize(width, height, format, levels > 1, levels)`.
- **CMPR tiles** hold four 8-byte blocks: top-left, top-right, bottom-left, bottom-right. Each block has two RGB565 colors, then four bytes of 2-bit indices, one byte per row, with the leftmost pixel in the top two bits. As in DXT1, when the first color is not greater than the second, index 3 is transparent.
- **RGB5A3 texels:** if the top bit is set, the rest is opaque 5:5:5 RGB; otherwise it's 3-bit alpha followed by 4:4:4 RGB.

To use one on the Wii: `GX_InitTexObj(&obj, data, width, height, format, wrap_s, wrap_t, levels > 1)`, then `GX_InitTexObjLOD` with a maximum LOD of `levels - 1`.

## `.gmd`: model

Written by `guarconv mesh convert` (`tools/converter/mesh.py`). One model, flattened: the NIF's node tree is gone, every shape is in the model's own space, and shapes sharing a material are merged into one **batch** with one GX display list. Morrowind is Z-up; so are models.

The file is meant to be loaded whole into one 32-byte-aligned buffer (then `DCFlushRange`): every array and display list starts on a 32-byte boundary, and all offsets count from the start of the file.

### Header (96 bytes)

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Magic `GMDL` |
| 4 | 2 | Version: 2; 3 for a skinned model (one with a skin section); 5 for an animated one (a skin section and an animation section; 4 had actors' idles in it). 1 had no collision; the engine needs a rebuilt pack |
| 6 | 2 | Number of batches |
| 8 | 2 | Number of textures |
| 10 | 1 | Fractional bits of texture coordinates (`frac` for `GX_VA_TEX0`) |
| 11 | 1 | Reserved, zero |
| 12 | 4 | Position scale (f32): model units per position step |
| 16 | 12 | Position center (3 × f32) |
| 28 | 4 | Bounding sphere radius (f32), around the center |
| 32 | 8 | Positions: offset (u32), count (u32) |
| 40 | 8 | Normals: offset, count |
| 48 | 8 | Colors: offset, count |
| 56 | 8 | Texture coordinates: offset, count |
| 64 | 8 | Collision section: offset (a multiple of 32), size; both 0 if the model has none |
| 72 | 8 | Skin section (versions 3 and 5): offset (a multiple of 32), size; both 0 in version 2 |
| 80 | 8 | Animation section (version 5): offset (a multiple of 32), size; both 0 before |
| 88 | 4 | Flags (u32, version 5): bit 0, some shapes are skinned in the NIF (not only moved by the animation: actors with the model wait for animation, as version 3's) |
| 92 | 4 | Reserved, zero |

An array with a count of 0 has offset 0. The batch table follows the header at offset 96.

### Batch table (32 bytes per batch)

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Display list offset |
| 4 | 4 | Display list size in bytes (a multiple of 32) |
| 8 | 2 | Texture index, or 0xFFFF for none |
| 10 | 2 | Triangle count (capped at 65535; for statistics) |
| 12 | 1 | Vertex attributes: bit 0 normal, bit 1 color, bit 2 texture coordinate, bit 3 matrix slot (a skinned batch: see the skin section). Position is always present |
| 13 | 1 | Vertex colors: 0 unused, 1 emissive, 2 ambient and diffuse (NiVertexColorProperty, resolved as OpenMW does) |
| 14 | 2 | Alpha flags, as NiAlphaProperty: bit 0 blending, bits 1–4 source factor, bits 5–8 destination factor, bit 9 alpha test, bits 10–12 test function, bit 13 no sorting. 0 = opaque |
| 16 | 1 | Alpha test threshold (0–255) |
| 17 | 1 | Render flags: bit 0 two-sided (no culling), bit 1 no depth test, bit 2 no depth write |
| 18 | 1 | Texture wrap, as NiTexturingProperty: 0 clamp both, 1 clamp S and wrap T, 2 wrap S and clamp T, 3 wrap both |
| 19 | 4 | Diffuse color and alpha (RGBA8) |
| 23 | 3 | Ambient color (RGB8) |
| 26 | 3 | Emissive color (RGB8) |
| 29 | 3 | Reserved, zero |

Batches are sorted: opaque first, then alpha-tested, then blended, so drawing them in order is correct within one model.

### Texture names

After the batch table, padded to 32 bytes: one entry per texture, a length byte and that many bytes of path, relative to the data folder, like `textures/tx_wood_brown_posts_02.gtx`. Padded to 32 bytes at the end.

### Vertex arrays

For `GX_SetArray`, each with the stride shown:

| Array | Element | Stride | GX format |
|---|---|---|---|
| Positions | 3 × s16 | 6 | `GX_VA_POS`, `GX_POS_XYZ`, `GX_S16`, frac 0 |
| Normals | 3 × s8, 64 = 1.0 | 3 | `GX_VA_NRM`, `GX_NRM_XYZ`, `GX_S8` (GX fixes the frac at 6) |
| Colors | RGBA8 | 4 | `GX_VA_CLR0`, `GX_CLR_RGBA`, `GX_RGBA8` |
| Texture coordinates | 2 × s16 | 4 | `GX_VA_TEX0`, `GX_TEX_ST`, `GX_S16`, frac from the header |

A position's model-space value is `center + scale × p`, so the engine puts `translate(center) × scale(scale)` in the model matrix rather than in the vertex format. Every model then uses the full 16-bit range, and one vertex format fits all models. Normals are already in model space; the scale is uniform, so the normal matrix is just the model's rotation.

### Display lists

A skinned batch's vertices start with their matrix slot, a byte (`GX_VA_PTNMTXIDX`, `GX_DIRECT`): 0, 3, ... 27 for `GX_PNMTX0` to `GX_PNMTX9`, then the indices as below. Its positions and normals are in skin space: the slot's matrix places them (see the skin section).

Each batch's list is a series of `GX_TRIANGLESTRIP` commands (byte `0x9A`: strip, vertex format 2), then `GX_TRIANGLES` commands (`0x92`) for the triangles no strip took, each followed by a u16 vertex count (at most 65,535), padded with `GX_NOP` (0x00) to a multiple of 32 bytes. Strips follow GX's order: triangle k is vertices k, k+1, k+2, with every odd triangle's winding flipped, so all keep the original front face. The converter joins triangles into strips because GX transforms every vertex it's sent; a strip of n triangles sends n + 2 vertices instead of 3n. Files written before strips (lists only) are still valid. Every vertex is a run of u16 indices (`GX_INDEX16`) in GX's attribute order: position, then normal, color, and texture coordinate if the batch has them. Front faces are counterclockwise, as in the NIF files.

Before `GX_CallDispList`, set the vertex descriptor to match the batch (`GX_SetVtxDesc(GX_VA_POS, GX_INDEX16)` and so on; `GX_NONE` for attributes the batch lacks), the arrays with `GX_SetArray`, and `GX_VTXFMT2`'s attribute formats.

### Skin section

Written by `tools/converter/skin.py` (versions 3 and 5); read by `scene/skinpose.c`. A skinned shape keeps its vertices in skin space, and each vertex moves by the weighted sum of its bones' matrices, as OpenMW's RigGeometry: per bone binding, `post × world × to_bone` (column vectors), where `world` is the bone's place in the skeleton, `to_bone` the NiSkinData's skin-to-bone transform for it, and `post` the NiSkinData's own. Each distinct mix of bindings and weights is an **envelope**: one matrix, the weighted sum, which the Wii works out per draw and loads into a slot. Weights are in eighths and a vertex keeps its four strongest bones; a batch uses at most ten envelopes (its palette). All big-endian; offsets from the section's start; arrays 4-byte aligned.

| Offset | Size | Field |
|---|---|---|
| 0 | 8 | Counts (u16 each): bones, bindings, envelopes, palettes (one per batch) |
| 8 | 20 | Offsets (u32 each): bones, bindings, envelopes, palettes, names |
| 28 | 4 | Reserved, zero |

- **Bones** (52 bytes): the parent (s16, an earlier bone, or −1), the name's offset in the names (u16), and the bone's transform relative to its parent (3×4 f32, row-major: rotation times scale, then translation; libogc's `Mtx`), as the file stands (the rest pose). Every ancestor of a bound bone is listed, parents first; the root's own transform is the identity unless it's a skeleton's `Bip01`, as for drawing.
- **Bindings** (100 bytes): the bone (u16), 2 reserved bytes, `to_bone` (3×4 f32), `post` (3×4 f32).
- **Envelopes** (20 bytes): how many bindings (u8, at most 4), 3 reserved bytes, then 4 × (binding u16, weight u16 in 256ths; the weights sum to 256). A vertex with no weights has an empty envelope: it collapses to the origin, as in OpenMW.
- **Palettes** (24 bytes), one per batch in batch order: how many envelopes (u8, at most 10; 0 for a batch that isn't skinned), a reserved byte, 10 × envelope (u16), 2 reserved bytes. Slot k holds palette entry k.
- **Names**: NUL-terminated, Windows-1252.

The model's center and scale quantize skin-space and model-space positions alike, and its bounding sphere covers the skinned shapes where the rest pose puts them (an animated model's: wherever its animation takes them, below).

### Animation section

Written by `tools/converter/anim.py` (version 5 only); read by `scene/animkeys.c`. Two things may be in it: the keyframe animations a model plays by itself (its tracks), and the animation set an actor moves by.

What a model plays by itself, as OpenMW plays it: an active NiKeyframeController's animation, at or under an NiBSAnimationNode or NiBSParticleNode whose flags have AutoPlay (0x20). Each track moves one bone of the skin section's skeleton; a shape under an animated node that isn't skinned in the NIF is bound to its own node with all its weight (one bone), so the Wii poses it the same way. Every copy plays in step, by one clock: OpenMW's rendering simulation time, which stops while the game is paused.

An actor's model names its set (`.gan`, below), which many models share; each actor plays its own part of it (`scene/actors.c`). The bounding sphere covers the animated shapes at 64 poses across the longest track's cycle, and an actor's in every group of its set (the dead's: in their death).

| Offset | Size | Field |
|---|---|---|
| 0 | 2 | Tracks (u16, at most 128) |
| 2 | 2 | Flags (u16): bit 1, an animation set's place follows the header |
| 4 | 4 | Tracks' offset (u32; past the set's place, if there is one) |
| 8 | 4 | Keys' offset (u32): one pool of f32 |
| 12 | 4 | Floats in the pool (u32) |

- **The set's place** (8 bytes, at offset 16, when flags bit 1 is set): the offsets of the set's pack name (NUL-terminated) and of the bone map: for each of the skin section's bones, its number in the set (u16), or 0xFFFF for one the set doesn't have.
- **Tracks** (96 bytes): the bone (u16), the mode (u8: 0 cycle, 2 reverse, 4 constant, OpenMW's extrapolation modes from the controller's flags; a 6 is written as 4, as OpenMW's switch defaults), a reserved byte; frequency, phase, start and stop (4 × f32; the track's time is `frequency × clock + phase`, kept within start and stop by the mode, OpenMW's ControllerFunction); the bone's own rotation (9 × f32, row-major), translation (3 × f32) and scale (f32), which a channel without keys keeps; then three channels, rotation, translation and scale, each 8 bytes: keys (u16; 0, none), kind (u8: 1 straight, 2 Hermite, 5 step), a reserved byte, the first key's float in the pool (u32).
- **Keys**: each the time, then the value (rotation: a quaternion w, x, y, z; translation: x, y, z; scale: one), then for Hermite keys the in and out tangents (as wide as the value). Times rise. Rotations are spherically interpolated (OpenMW's slerp, the short way) or stepped; translations and scales straight, by a cubic Hermite curve (quadratic keys; TCB keys, whose tangents the converter works out as OpenMW's KeyMapT does at load), or stepped (a step takes the next key's value past halfway, as OpenMW's constant keys). Rotations given as three separate angles (XYZ keys) are sampled at 30 a second into quaternion keys.

### Collision section

Written by `tools/converter/collision.py`; read by `scene/model.c` and `scene/cellcollide.c`. The triangles the player bumps into, in the model's own space, chosen as OpenMW chooses them (`components/nifbullet/bulletnifloader.cpp`): a RootCollisionNode's shapes if the model has one (an empty one: none, "the camera only"), else every shape, hidden ones included; none with an `NC` string on the root; `MRK` leaves out "Tri EditorMarker" shapes; AvoidNode shapes and switched-off NiCollisionSwitch children are left out; switch nodes count their first child only. Both faces of a triangle count once (collision is two-sided). The triangles come in the order OpenMW's Bullet meets them, each shape's by Bullet's own tree (`tools/converter/bvhorder.py`): when a body touches two at once, the last counts. Header (64 bytes):

| Offset | Size | Field |
|---|---|---|
| 0 | 12 | Center (3 × f32): a position is `center + scale × p` |
| 12 | 4 | Scale (f32) |
| 16 | 16 | Bounding sphere: center (3 × f32), radius (f32), model space |
| 32 | 8 | Counts (u16): vertices, triangles, tree nodes, then flags (0) |
| 40 | 12 | Offsets from the section's start (u32): vertices, triangles, nodes |
| 52 | 12 | Reserved, zero |

Vertices are 3 × s16 (6 bytes each, padded to 4 at the end), triangles 3 × u16 vertex indices (padded to 4), and the tree's nodes 16 bytes each: the box's minimum and maximum (3 × s16 each, in the same steps as the vertices), then two u16. A leaf has `count` (the second u16) triangles from `first` (the first); an inner node has `count` 0, its first child is the next node and `first` is its second child. Node 0 is the root; the triangles are ordered so each leaf's are together, at most 8 to a leaf, split at the median along the longest side.

## `.gan`: animation set

Written by `guarconv pack build` (`tools/converter/animset.py`); read by `scene/animset.c`. The animations of the actors that share a skeleton and its `.kf` files, once: the game's 95 sets, 8.6 MB, serve 2,878 models. In the pack as `anims/<skeleton>.gan`, or `anims/<skeleton>+<file>.gan` when `.kf` files besides its own count (`anims/xbase_animkna+xargonian_swimkna.gan`). Big-endian; offsets count from the start of the file; arrays 4-byte aligned.

What's in it is what an actor plays as it wanders: `idle` to `idle9`, walking, turning and swimming each way, `runforward` and `swimrunforward`; and of `death1` and `swimdeath` only the last pose, for those that start dead. Each group comes from the last of the `.kf` files that has it (OpenMW's `Animation::play`), and its times count from its own start.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Magic `GANS` |
| 4 | 2 | Version: 1 |
| 6 | 2 | Bones (u16, at most 128) |
| 8 | 2 | Groups (u16) |
| 10 | 2 | The movement root's bone (u16; `Bip01`, else "Root Bone"; 0xFFFF for none) |
| 12 | 24 | Offsets (u32 each): bones, groups, tracks, vector keys, rotation keys, names |
| 36 | 12 | Vector keys, rotation keys, and the names' size (u32 each) |

- **Bones** (56 bytes): the name's offset in the names (u32), then the bone's own rotation (9 × f32, row-major), translation (3 × f32) and scale (f32), which a channel without keys keeps.
- **Groups** (32 bytes): the name's offset (u32); the length, loop start and loop stop, in seconds from the group's start (3 × f32); how fast the movement root goes along the ground, units a second (f32: OpenMW's `Animation::getVelocity`, what a walk's speed is reckoned from); the start in the `.kf` (f32, for reading only); its first track (u32; one track a bone, in the bones' order); a reserved u32.
- **Tracks** (16 bytes): the first rotation key and the first vector key (u32 each: translations, then scales), then how many rotation, translation and scale keys (u16 each) and a reserved u16. A channel with none keeps the bone's own.
- **Rotation keys** (10 bytes): the tick (u16; a 120th of a second), then a quaternion w, x, y, z (4 × s16, in 32767ths). Interpolated straight, not spherically (no sines for each bone): the converter puts spherical ones between keys more than 20 degrees apart, so the two never differ by a tenth of a degree.
- **Vector keys** (16 bytes): x, y, z (3 × f32; a scale in x), the tick (u16), a reserved u16.

Keys that interpolating their neighbours gives anyway are left out. The movement root's translation along the ground moves the actor instead of the drawing (OpenMW's `ResetAccumRootCallback`; actors accumulate X and Y).

## `.gcl`: cell

Written by `guarconv pack build` (`tools/converter/cells.py`); read by `scene/cell.c`. One cell's placed objects, ready to draw: every object whose model is in the pack, with its world matrix and bounding sphere worked out by the converter, grouped by model, and the objects with local scripts. Big-endian; offsets count from the start of the file. In the pack as `cells/int/<name>.gcl` (the name as in the game, lowercased) and `cells/ext/<x>,<y>.gcl`; cells with nothing to draw and no scripts to run aren't written.

### Header (128 bytes)

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Magic `GCEL` |
| 4 | 2 | Version: 9 (8 had nobody's Hello setting, and is still read: nobody greets the player; 7 had no path grids, AI, water or tree of solid objects, 6 no own scale in the creatures' table, 5 no creatures' table, 4 no scales for scripted objects, 3 no scripted objects or names, 2 no identities, 1 no lights; the engine needs a rebuilt pack) |
| 6 | 2 | Flags: 1 interior, 2 the start is where OpenMW puts the player in an interior (World::findInteriorPosition: a door's destination, or the first static), 4 has its own lighting, 8 an exterior in a snowy region (its region's weather has snow or blizzards: Solstheim's), where the engine sees less far, 16 it has water, at the height below, 32 an interior that behaves like an exterior (Mournhold's squares) |
| 8 | 4 | Number of models |
| 12 | 4 | Number of placed objects |
| 16 | 4 | Model table offset (128: right after the header) |
| 20 | 4 | Placed objects' offset (a multiple of 32) |
| 24 | 4 | Ambient light, RGBA8 (from AMBI; dark interiors brightened to OpenMW's minimum interior brightness, 0.08) |
| 28 | 4 | Sunlight (directional light), RGBA8 |
| 32 | 4 | Fog color, RGBA8 |
| 36 | 4 | Fog density, f32 |
| 40 | 12 | Bounds of all the objects' spheres: minimum x, y, z (f32) |
| 52 | 12 | Maximum x, y, z |
| 64 | 12 | Start position (f32): where OpenMW puts the player going to this interior (their feet; flag 2), else the middle of the bounds |
| 76 | 4 | Start direction: rotation about Z in radians (0 faces +Y, clockwise) |
| 80 | 4 | Number of lights |
| 84 | 4 | Lights' offset |
| 88 | 4 | Identities' offset (one per placed object, after the lights) |
| 92 | 4 | Doors' offset (after the identities), or 0: no doors |
| 96 | 4 | Scripted objects' offset (after the doors, a multiple of 4), or 0: none |
| 100 | 4 | Names' offset (after the scripted objects, a multiple of 4), or 0: no placed objects |
| 104 | 4 | The cell's name for scripts (GetPCCell), NUL-terminated, or 0: none (packs from before it). As OpenMW's World::getCellName: an interior's or a named exterior's own name, else its region's name (or the region's ID), else the sDefaultCellname setting ("Wilderness") |
| 108 | 4 | Actors' offset (after the names, a multiple of 4), or 0: none |
| 112 | 4 | The path grid's offset (after the actors, a multiple of 4), or 0: none, or nobody to walk it |
| 116 | 4 | The height of its water (f32, with flag 16) |
| 120 | 4 | The offset of the tree of its solid objects (after the path grid, a multiple of 32), or 0: nothing solid |
| 124 | 4 | Reserved, zero |

### Model table (16 bytes per model)

The offset of the model's pack name (NUL-terminated, after the table, like `meshes/o/contain_barrel_01.gmd`), the index of its first placed object, how many it has, and a reserved u32. A model's objects are consecutive, so the engine draws each model's copies in a row.

### Placed objects (80 bytes each)

| Offset | Size | Field |
|---|---|---|
| 0 | 48 | World matrix: 3 rows of 4 f32, a GX `Mtx` (rotation × scale in the first three columns, translation in the fourth) |
| 48 | 12 | Bounding sphere center, world space (f32) |
| 60 | 4 | Bounding sphere radius (f32) |
| 64 | 16 | Its point lights: 8 u16, the cell light (an index into the lights) for each GX light slot, or `0xFFFF`; slot 7 is always empty (it's the sun's) |

The rotation is OpenMW's (`Misc::Convert::makeOsgQuat`): about Z, then Y, then X, each by the negated angle from the reference's `DATA`; creatures and NPCs only turn about Z. The scale is the reference's `XSCL`, times what OpenMW's drawing adds (`Class::adjustScale`): a creature's record's scale; an NPC's race's weight along the model's X and Y and its height along Z (applied before the turn). The engine puts this matrix between the view and the model's own center-and-scale matrix, and divides the scale out for the normal matrix.

### Lights (48 bytes each)

| Offset | Size | Field |
|---|---|---|
| 0 | 12 | Position, world space (f32): the placed light's `AttachLight` node, or its origin |
| 12 | 4 | Reach (f32): the light's radius × 1.75 (OpenMW's light radius multiplier); objects farther away don't get it |
| 16 | 12 | Attenuation: constant, linear, quadratic (f32), as OpenMW's `configureLight` works them out from Morrowind.ini's `[LightAttenuation]` |
| 28 | 4 | Color, RGBA8 |
| 32 | 2 | LHDT flags (flicker, pulse, fire, ...) |
| 34 | 1 | GX light slot, 0-6 |
| 35 | 13 | Reserved, zero |

The converter picks each object's lights (those that reach its sphere, strongest first, at most seven) and colours the lights so that two lights an object needs never share a slot. Negative lights and lights that start off aren't written.

### Identities (8 bytes each)

One per placed object, in the same order: who the object is, for the world state (`world/worldstate.h`), as Morrowind and OpenMW name placed objects.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Its number in the content file that created it (the low 24 bits of `FRMR`) |
| 4 | 2 | That file's place in the load order: the `content:` lines of `pack/info.txt`, from 0. A plugin that changes a master's object keeps the master's file and number |
| 6 | 2 | Flags: 1 an actor (turns about Z only), 2 its triangles don't collide (an item that can be picked up: OpenMW gives them none; an actor, which collides by its box instead) |

### Doors

The placed doors: those that lead somewhere (teleport doors, with `DODT`) and those that swing open: a u32 count and a reserved u32, then 44 bytes for each, then their strings (NUL-terminated, the game's bytes: Windows-1252).

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | The door: an index into the placed objects |
| 4 | 12 | Where it puts the player (their feet), f32, as `DODT` has it |
| 16 | 12 | The player's rotation there: about X, Y, Z in radians, as `DODT` has it (the engine uses Z) |
| 28 | 2 | Flags: 1 it leads outside (the exterior cell is the one the position is in), 2 locked, 4 it leads nowhere: it swings open (the position, rotation and destination strings are empty), 8 trapped (`TNAM`): actors leave it alone |
| 30 | 2 | Lock level (`FLTV`; 65535 when only a key opens it, as OpenMW reads a key without a level) |
| 32 | 4 | Offset of the destination interior's name (as `coc` takes it; empty outside) |
| 36 | 4 | Offset of the door's name (`FNAM`) |
| 40 | 4 | Offset of the destination's name to show, as OpenMW's `World::getCellName`: an interior's name, an exterior's own name, else its region's, else `sDefaultCellname` |

### Scripted objects

The objects whose records have a script (`SCRI`): their local scripts, which run every frame while the cell is active (`script/localscripts.c`). A u32 count and a reserved u32, then 48 bytes for each, then their strings (NUL-terminated, Windows-1252, each written once). Drawn or not (an object without a model isn't; deleted references are left out), in the order OpenMW runs them (`LocalScripts::addCell`, `CellStore`'s types): activators, potions, apparatus, armor, books, clothing, containers, creatures, doors, ingredients, lights, lockpicks, misc items, NPCs, probes, repair items, weapons; within a type, as the cell lists them.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Its number in the content file that created it (as the identities) |
| 4 | 2 | That file's place in the load order |
| 6 | 2 | Flags: 1 an actor |
| 8 | 4 | Its index in the placed objects, or `0xFFFFFFFF` if it isn't drawn |
| 12 | 12 | Where it's placed (f32, `DATA`) |
| 24 | 12 | Its rotation (f32, `DATA`) |
| 36 | 4 | Its scale (f32, `XSCL`; 1 without one) |
| 40 | 4 | Offset of its object's ID, as the game spells it |
| 44 | 4 | Offset of its script's ID |

### Actors

The placed creatures and NPCs, for putting them on the ground as OpenMW's `World::adjustPosition` does (`scene/actorsettle.c`), for the player and each other to walk into (`scene/cellcollide.c`), and for their own lives (`scene/actors.c`): a u32 count and the offset of their names (u32; 0 in a pack from before them), then 64 bytes for each, then their AI packages, then strings, then at that offset where each one's name is (u32 each, in the same order: what you see over them, their record's `FNAM`).

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | The actor: an index into the placed objects |
| 4 | 2 | Flags: 1 traced down onto the ground (it has a box, and doesn't fly or swim where it's placed; the Wii works it out again for the living, wherever they've got to, and goes by this for the dead); 2 it starts dead (no health in its record), so nothing collides with it (OpenMW turns a dead actor's collision off once its death has played); 4 on two legs; 8 it walks, 16 swims, 32 flies (ESM::Creature's flags; an NPC walks and swims on two legs); 64 an NPC; 128 its box turns with it; 256 it always has something to say hello with, whatever the game's state (`tools/converter/greetings.py`): the others never greet the player |
| 6 | 1 | Its Hello setting (`AIDT`; 255 if it's more): the player has to come this near for it to greet them, times `iGreetDistanceMultiplier` |
| 7 | 1 | Its AI packages |
| 8 | 12 | Its collision box's half extents (f32), as placed: scaled by its reference's and a creature's record's scale (an NPC's isn't scaled by its race: OpenMW's `Npc::adjustScale` leaves collision alone), but not turned |
| 20 | 12 | The box's center from the actor's origin (f32), likewise |
| 32 | 4 | The reference's own scale (f32, `XSCL`; 1 without one), what `GetScale` says. Moving it (`scene/cellstate.c`) keeps what its matrix has beyond this: the record's scale, the race's proportions |
| 36 | 16 | Its speeds (4 × f32, units a second): walking, running, swimming, flying, worked out as OpenMW does from the game's settings, its Speed, Athletics and Strength, and what it carries (`tools/converter/actorstats.py`) |
| 52 | 4 | What its animations' movement is multiplied by (f32): its scale, and an NPC's race's weight |
| 56 | 4 | Its AI packages' offset |
| 60 | 4 | What its speed is multiplied by in the air (f32), as OpenMW does: `fJumpMoveBase` and `fJumpMoveMult` by its Acrobatics, at most 1 |

The box is OpenMW's (`PhysicsSystem::addActor`, `MWPhysics::Actor`): the drawn model's "Bounding Box" node, else the record's own model's, else the box round that model's collision triangles, standing on the origin. A creature with no box has zeros and isn't traced (it only goes 20 up). OpenMW turns a box with its actor unless it's centered on it and as wide as it's deep, within a tenth.

An AI package (36 bytes; an actor's are in a row, in its record's order; those with the same share them): its kind (u8: 1 wander, 2 travel, 3 follow, 4 escort, 5 activate), whether it repeats (u8), the chances of `idle2` to `idle9` in 100 (8 × u8), its hours, how far it wanders and the hour it was meant for (3 × u16), where it goes (3 × f32), and the offsets of two strings (u32 each, 0 for none): whom it follows or what it uses, and the interior that's in.

### Path grid

The points the cell's actors walk along (its `PGRD`; `tools/converter/pathgrids.py`, `ai/pathgrid.c`). The number of points (u16), a reserved u16, the number of links (u32); then 20 bytes a point: x, y, z (3 × s32, from the cell's corner outside), its first link (u16), the part of the grid it's in (u16: two points are in the same part when each can be reached from the other, OpenMW's strongly connected components), its links (u8), 3 reserved bytes; then the links, each the point it leads to (u16).

### Solid objects

A tree over what can be walked into, so that a step finds what's near without looking at every object (`tools/converter/solids.py`, `scene/celltree.c`): the placed objects with collision triangles, by the box round them as placed, and the doors without any, by their sphere (they're faced all the same). Items and actors aren't in it.

| Offset | Size | Field |
|---|---|---|
| 0 | 12 | Center (3 × f32): a box's corner is `center + scale × p` |
| 12 | 4 | Scale (f32) |
| 16 | 8 | Nodes and objects (u32 each) |
| 24 | 8 | Their offsets in the file (u32 each) |

The nodes are the collision section's (16 bytes), a leaf having at most 2 objects; an object is its index in the placed objects and its model's in the model table (2 × u16). The boxes are 0.1 units bigger all round than they need to be, for how the Wii's floats round far from the middle of the world.

### Names (8 bytes each)

One per placed object, in the same order: its object's ID, for scripts that name it (`"chest_01"->Disable`). Then the IDs (NUL-terminated, Windows-1252, each written once).

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | The ID's hash: 32-bit FNV-1a over its bytes with ASCII letters lowercased (offset basis `0x811c9dc5`, prime `0x01000193`; `scriptlocals_hash`) |
| 4 | 4 | Offset of the ID, as the cell's reference spells it |

**`pack/cells.txt`** lists the cells: one per line, `int` or `ext`, a tab, the pack name, a tab, and the cell's name (interiors, as the console's `coc` takes it) or `x,y`. Names keep the game's bytes (Windows-1252).

## `.gtr`: terrain

Written by `guarconv pack build` (`tools/converter/terrain.py`); read by `scene/terrain.c`. One exterior cell's land, compact: the Wii builds the mesh (a regular grid) when it loads the cell. In the pack as `terrain/<x>,<y>.gtr`. Big-endian.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Magic `GTER` |
| 4 | 2 | Version: 1 |
| 6 | 2 | Flags: 1 has vertex colors |
| 8 | 8 | Cell x, y (s32) |
| 16 | 2 | Number of textures |
| 18 | 2 | Reserved |
| 20 | 20 | Offsets of the heights, normals, colors (0 if none), quad textures, and texture names |
| 40 | 8 | Lowest and highest height (f32, world units) |
| 48 | 16 | Reserved |

- **Heights:** 65 × 65 s16, row by row from the cell's south-west corner (y, then x): the height / 8 (Morrowind's heights are multiples of 8). Vertex (x, y) is at (cell x × 8192 + 128x, cell y × 8192 + 128y).
- **Normals:** 65 × 65 × 3 s8, 64 = 1.0. The last row and column are the next cell's first, and corners average their neighbors, as OpenMW does.
- **Colors:** 65 × 65 RGB8, the same way.
- **Quad textures:** 66 × 66 u8, an index into the texture names for every quad from −1 to 64 (the ring belongs to the neighboring cells). The texture grid (16 × 16 per cell, from VTEX) is placed as OpenMW places it: texture cell (r, c) covers quads 4r + 1 to 4r + 4 in x and 4c − 1 to 4c + 2 in y.
- **Texture names:** a length byte and the pack name of each `.gtx`, as in `.gmd`.

The Wii weighs each vertex's textures by the four quads around it, so textures blend over two quads where they meet (like OpenMW's blend map), and a quad's blend uses at most four textures. Each of the 4 × 4 chunks draws its quads grouped by their four textures in one pass; ground textures repeat once per four quads.

## `.gmu`: music

Written by `guarconv music build` (`tools/converter/music.py`, with ffmpeg); read by `audio/music.c`. One track as IMA ADPCM, 4 bits a sample: ffmpeg decodes the game's MP3 and encodes it (`-c:a adpcm_ima_wav -block_size 1024`, 48 kHz stereo: the rate ASND mixes at, so it plays without resampling), and the converter keeps its blocks. Loose files, not in the pack: `guar/data/music/<kind>/<name>.gmu`, listed in `music/music.txt` (kind, path, and seconds per line, tab-separated; kind is the game's folder: explore, battle, special).

Header (32 bytes, big-endian): magic `GMUS`, version u16 (1), channels u16 (2), sample rate u32 (48000; the engine refuses other rates), block size u32 (1024), frames per block u32 (1017), block count u32, frames u32 (the track's length), 4 reserved bytes. Then the blocks, as in Microsoft's IMA ADPCM WAV: per channel a 4-byte header (the first sample, s16 little-endian, then the step index), then 4-byte groups of 8 samples (low nibble first), the channels taking turns. The engine decodes with ffmpeg's exact step formula, `((2 × delta + 1) × step) >> 3`, and matches ffmpeg's decoding sample for sample (`tests/host/test_ima.c`).

## Window pieces: `ui/*.gtx`

Written by `pack build` (`tools/converter/uiskin.py`): the game's window textures that OpenMW's MyGUI skins use (`textures\menu_thick_border_*`, `menu_thin_border_*`, `menu_button_frame_*`, `menu_head_block_*`, `menu_divider`), each a `.gtx` (above) of its own size in RGB5A3, one level, at `ui/<name without menu_>.gtx`. All are powers of two, so GX repeats an edge along a side. Read by `ui/uiskin.c`; with any missing, the menus are drawn plain.

The journal's book is there too, read by `ui/bookskin.c`: `ui/book.gtx` and `ui/bookmark.gtx` (`textures\tx_menubook.dds` and `tx_menubook_bookmark.dds`, stored as the world's textures are, one level of at most 512 x 512), and the words written on it that are its buttons, as they are and pointed at (`ui/book_<word>_idle.gtx`, `_over.gtx`: `tx_menubook_*`, RGB5A3, at most 256 x 64). A mod's larger ones are its first mipmap that's no larger, or halved. What's missing is drawn plain.

## Splash pictures: `splash/*.gtx` and `pack/splash.txt`

Written by `pack build` (`tools/converter/splash.py`): each image under `Splash` (loose or in an archive) becomes a `.gtx` (above) of 640 x 480 RGB565, one level, at its name with `.gtx` for its extension (`Splash\Splash_Netch.tga` becomes `splash/splash_netch.gtx`). When two share a name but for the extension (a mod's `.dds` beside the game's `.tga`), both keep it, `splash/splash_netch.tga.gtx` and `splash/splash_netch.dds.gtx`, as OpenMW shows both. `pack/splash.txt` lists their pack names, one a line. The Wii's loading screen picks from that list (`ui/loadscreen.c`).

## `.gfn`: font

Written by `guarconv pack build` (`tools/converter/font.py`); read by `gfx/fontlayout.c` and drawn by `gfx/font.c`. The game's own bitmap font, which OpenMW uses for its interface: the one Morrowind.ini names (`Fonts_Font_0`, the game's `magic_cards_regular`), from `Fonts/<name>.fnt` and its `.tex` in the player's data. In the pack as `fonts/default.gfn` (and `fonts/scroll.gfn` from `Fonts_Font_2`, the Daedric one, for later).

The menus' fonts (`fonts/menu/<name>.gfn`, the choices of the `ui.font` setting) are the same format, built "tight": the line is cut to the ink of the letters and digits (from the top of the tallest to the bottom of the lowest descender, texels at least a quarter opaque) plus a texel above and below, the size is that height, and every glyph's bearing y moves up to match. `magiccards`, `gothic` and `gothiclarge` are built from the player's `magic_cards_regular`, `century_gothic_font_regular` and `century_gothic_big`; `alegreya`, `fira` and `montserrat` are copied from `tools/converter/menufonts/`, which `tools/make_menufonts.py` bakes from the free fonts (anti-aliased with Pillow into a `.fnt` and `.tex` as the game's would be, then built the same way).

When the game's font can't be built, `fonts/default.gfn` is OpenMW's MysticCards, copied from `tools/converter/fallbackfonts/standin.gfn` (baked by `tools/make_fallbackfont.py`; not tight, each byte its own glyph, with no stand-ins).

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Magic `GFNT` |
| 4 | 2 | Version: 1 |
| 6 | 1 | GX texture format: `GX_TF_IA4` (0x02) |
| 7 | 1 | Reserved, zero |
| 8 | 4 | The font's size (f32): a line's height in pixels |
| 12 | 2 | Atlas width, texels (a multiple of 8) |
| 14 | 2 | Atlas height, texels (a multiple of 4) |
| 16 | 4 | Offset of the texels (8224: after the glyphs) |
| 20 | 4 | Size of the texels in bytes (width × height) |
| 24 | 1 | The glyph for a text cursor (124, `|`, as OpenMW) |
| 25 | 7 | Reserved, zero |

**Glyphs:** 256 of 32 bytes, one per byte of the game's Windows-1252 text: the glyph's rectangle in the atlas (x, y, width, height: u16 texels; 0 × 0 when there's nothing to draw), then f32s: the drawn width and height (the `.fnt`'s, cut to whole pixels), the advance (width plus kerning right), and the bearing x and y (kerning left; the font's size less the glyph's ascent). As MyGUI lays text out for OpenMW, a glyph is drawn at the pen plus its bearing, from the line's top, and the pen moves on by bearing x plus advance. The converter has already applied OpenMW's stand-ins for characters the game's fonts lack (‘ shows as ', À as A), as MyGUI ends up applying them: only where the stand-in's glyph comes before the character's own.

**Texels:** the glyphs' rectangles only, packed in rows a texel apart, as GX's IA4 (alpha in the top four bits, intensity in the bottom four), in 8 × 4 tiles of 32 bytes, left to right, then down. The texels start 32-byte aligned when the file is loaded so.

## Script compiler input

Written by `tools/converter/scripts.py`; read by `tools/scriptc` (OpenMW's script compiler, on the PC). What OpenMW's `MWScript::CompilerContext` asks the game, as text in Windows-1252 with tab-separated fields (record IDs can have spaces):

```
GUARSCRIPTS 1
global	<name>	<s|l|f>        a global variable (GLOB) and its type (FNAM)
object	<id>	<script>       a record scripts can name (isId's types), its script (SCRI), or "-"
script	<id>	<bytes>        a script (SCHD's name); its text (SCTX) is the next <bytes> bytes
result	<key>	<script>	<bytes>   what a dialogue response does (INFO's BNAM): the next <bytes> bytes, for a
                             speaker with this script ("-" for none), whose variables it can use
```

`scriptc` answers, a tab-separated line a script: `ok <script> <instructions> <shorts> <longs> <floats> <warnings>` or `failed <script> <errors>`, each after the compiler's own messages about it (`Error: <script> line L, column C (text): message`), then `total <scripts> <compiled> <failed> <warnings>`. With `--results` it compiles the results instead of the scripts, as OpenMW's `DialogueManager::compile` does (no `begin` or `end`), each named after its key.

## `.gsc`: compiled script

Written by `tools/scriptc` (OpenMW's compiler; `pack build` puts each as `scripts/<id>.gsc`, the ID lowercased); read by `script/scriptstore.c` and run by `script/scriptvm.c` (a port of OpenMW's interpreter). One script's `Interpreter::Program` and its local variables. Scripts that fail to compile aren't in the pack, as OpenMW ignores them. Big-endian.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Magic `GSCR` |
| 4 | 2 | Version: 1 |
| 6 | 2 | Reserved, zero |
| 8 | 4 | Instructions |
| 12 | 4 | Integer literals |
| 16 | 4 | Float literals |
| 20 | 4 | String literals |
| 24 | 4 | Size of the string literals' text, bytes |
| 28 | 2 | Local shorts |
| 30 | 2 | Local longs |
| 32 | 2 | Local floats |
| 34 | 14 | Reserved, zero |

Then, each 4 bytes: the instructions (OpenMW's 32-bit codes: segment, opcode and argument), the integer literals (s32), the float literals (f32), the offset of each string literal into the text; then the text (each literal ending in NUL); then the local variables' names, each ending in NUL: the shorts', then the longs', then the floats', in the order the script declares them.

## Dialogue: `dialogue/*`

Written by `tools/converter/dialogue.py` (its results compiled by `tools/scriptc`); read by `game/dialoguefile.c` and `game/journal.c`. When you talk to someone, OpenMW runs its filter over every response in the game to find their greeting and what they'll talk about. Most responses name the one person who says them, so here each speaker has their own, and only the 6,000 or so that don't are gone through for everyone. The voice topics (Hello, Idle, Attack, ...) aren't in these files yet: they come with the voices. All big-endian; texts are NUL-terminated Windows-1252; IDs are lowercased (ASCII letters only, as OpenMW compares them).

**`dialogue/common.gdl`** stays in memory. Magic `GDLC`, version u16 (1), reserved u16; then where each of its eight parts is and how many it has (u32 each), in this order:

| Part | Each | What |
|---|---|---|
| Names | u32 | Everything a response can ask for by name (races, classes, factions, cells, items, quests, variables), sorted: its offset in the text. A name below is its place here; `0xFFFF` is none, or anyone |
| Topics | 12 bytes | Every topic, greeting, persuasion, voice and journal topic, sorted by ID: its title's offset (u32), its first response and how many it has among those below (2 × u16), its type (u8: 0 topic, 1 voice, 2 greeting, 3 persuasion, 4 journal), 3 reserved bytes |
| Responses | 32 bytes | Those that don't name their speaker, by topic, in the topic's order (below) |
| Conditions | 8 bytes | What the responses ask for besides (below) |
| Factions | 120 bytes | Sorted by name: its name (u16), the two attributes and the seven skills its ranks ask for (2 × u8, 7 × s8, -1 for none), whether it's hidden (u8), its title's and its ten ranks' titles' offsets (11 × u32), its first reaction and how many (2 × u16), then for each rank the two attributes, the main skill and the favoured skills it asks for (4 × u8) and the reputation (s16) |
| Reactions | 4 bytes | Towards another faction (its name, u16) and how it feels about its members (s16; the lowest where a faction names one twice, as OpenMW) |
| Speakers | 16 bytes | Every NPC, and each creature with something to say, sorted by the 64-bit hash of its ID (as `pack_hash`): the hash (u64), and where its part of `speakers.bin` is and its size (2 × u32) |
| Text | 1 byte | The titles and names |

A **response** (OpenMW's `ESM::DialInfo`):

| Offset | Size | Field |
|---|---|---|
| 0 | 2 | Its topic: the topic's place in the topics |
| 2 | 2 | Its place among all of that topic's responses, those of named speakers too: which comes first |
| 4 | 10 | The speaker's race, class and faction, the player's faction, and the cell, whose name only has to begin so (names, 5 × u16); the speaker's faction can also be `0xFFFE`: none at all (`FNAM` "FFFF") |
| 14 | 3 | The speaker's rank at least, their sex (0 a man, 1 a woman), the player's rank at least (s8 each; -1: any) |
| 17 | 3 | How many conditions (u8), and the first (u16) |
| 20 | 2 | How much the speaker has to like the player, at least (s16) |
| 22 | 6 | Its answer in `answers.bin`: its size (u16) and offset (u32) |
| 28 | 4 | Its ID's hash (32-bit FNV-1a, as `scriptlocals_hash`), for the journal |

A **condition** (`SCVR`): what it asks (u8: `ESM::DialogueCondition`'s functions, 0 to 73 as numbered in the game's files, then the ones with a variable: a global, a local, how far a quest is, an item, the dead, and not: this ID, faction, class, race, cell, local), how it compares (u8: 0 =, 1 !=, 2 >, 3 >=, 4 <, 5 <=; 128 more when the value is a float), its variable (a name, u16), and the value (s32 or f32).

**`dialogue/speakers.bin`** has a part for each speaker, all kept in memory (14 KB at most, 128 bytes for half of the game's 3,085; 1 MB): 88 bytes of what they are, then the responses that name them and those' conditions (as above; the first condition counts from their own), then their texts.

| Offset | Size | Field |
|---|---|---|
| 0 | 6 | Magic `GDLS`, version u16 (1) |
| 6 | 6 | Race, class, faction (names, 3 × u16) |
| 12 | 2 | Gold for bartering (u16) |
| 14 | 2 | Rank in the faction (s8, -1 none); flags (u8): 1 an NPC, 2 a woman, 4 takes people to other places, 8 dead from the start |
| 16 | 4 | Level (s16), disposition and reputation (2 × u8) |
| 20 | 4 | How many responses and conditions follow (2 × u16) |
| 24 | 8 | Services (u32, `ESM::NPC::Services`); fight, flee, alarm and hello (4 × u8) |
| 32 | 10 | Their name, class, race, rank and script: offsets in the texts (5 × u16) |
| 42 | 36 | Attributes (8 × u8) and skills (27 × u8), worked out by OpenMW's rules for those whose record leaves that to the game; a reserved byte |
| 78 | 6 | Health, magicka and fatigue (3 × u16; 0 for those the game works out) |
| 84 | 4 | What the clothes and armor they have on are worth (u16), which people remark on; a reserved u16 |

**`dialogue/answers.bin`** has the answers, topic by topic in the topics' order, each different one once in its topic, read when it's said (and a topic's together when the journal opens it): its text's length and how many programs (2 × u16); for each program 8 bytes: whose it is (the speaker's script's name's hash, u32; 0 for anyone else), its offset from the answer's start and its size (2 × u16); then the text, then the programs, each a [`.gsc`](#gsc-compiled-script), on 4-byte boundaries. A result has more than one program when some speakers' scripts have a variable it names: OpenMW compiles it with the speaker's own variables; those that come out the same are there once, and a result's program leaves out the variables' names (they're the script's).

**`dialogue/quests.bin`** has the quests and their journal entries, texts and all (kept in memory: the journal lays out all of its pages as it opens). Magic `GDLQ`, version u16 (2), how many quests (u16), how many entries and the texts' size (2 × u32). Then 20 bytes a quest, sorted by the 32-bit hash of its ID: the hash, and its ID's and its name's offsets in the texts (3 × u32), its first entry, how many it has, and a number that quests of the same name share (3 × u16; beginning one of them again reopens the others, `Journal::addEntry`, and the journal lists them as one), a reserved u16. Then 16 bytes an entry: its index (s32), its ID's hash (u32), its text's offset in the texts (u32; an empty one isn't shown), what it is (u8: 0 an entry, 1 the quest's name, 2 it ends the quest, 3 it begins it again), 3 reserved bytes. Then the texts, NUL-terminated, each once.

## `pack/items.bin`: items and who starts with them

Written by `tools/converter/items.py`; read by `game/itemfile.c`, kept in memory. Every item of the load order, every random list of them (levelled lists, `LEVI`), and what each person, creature and container has to begin with. Big-endian: magic `GITM`, version u16 (1), reserved u16; then where each of its six parts is and how many it has (2 × u32 each), in this order, each part on an 8-byte boundary:

| Part | Each | What |
|---|---|---|
| Items | 32 bytes | Sorted by ID (its 64-bit hash, as a file's name's in the [pack](#pak-pack), only A to Z lowercased; no two have the same): the hash (u64), what it's called and its ID as it's spelled (2 × u32, offsets in the text; an item without a name is called its ID), its weight (f32) and value (s32), its script's name's 32-bit hash (u32, as `scriptlocals_hash`; 0 for none), the number of the item it's kept as (u16: `gold_005`, `gold_010`, `gold_025` and `gold_100` are pieces of `gold_001` once someone has them, any other is itself), its kind (u8: 0 potion, 1 apparatus, 2 armor, 3 book, 4 clothing, 5 ingredient, 6 light, 7 lockpick, 8 misc, 9 probe, 10 repair tool, 11 weapon), 0 (u8) |
| Lists | 16 bytes | Sorted likewise: the hash (u64), its first entry (u32) and how many (u16), its chance of giving nothing in 100 (u8), its flags (u8: 1 when it's given several times over, each time is picked for itself; 2 it picks from all levels up to the player's, not just the highest of those) |
| List entries | 4 bytes | An item's number, or a list's (the lists' follow the items'; `0xFFFF` is something that isn't in the game, which gives nothing), and the player's level it's for (2 × u16) |
| Holders | 16 bytes | Everyone and every container that can have things (65,535 at most), sorted likewise: the hash (u64), its first entry (u32) and how many (u16), what it is (u8: 0 a container, 1 a creature, 2 a person), flags (u8: 1 the game places more than one of this person or creature) |
| Holder entries | 4 bytes | An item's or a list's number (u16) and how many (s16; below 0 a shop's, which is restocked; more than 32,767 are in several entries, a million at most, and 10,000 of a list that picks each time) |
| Text | bytes | Windows-1252, NUL-terminated, each once |

A list that can give a person clothes or armor isn't among what they have: the converter has picked from it already, as `npcs.py` has for how they look, and its picks are there instead.

## `pack/gmst.bin`: game settings

Written by `tools/converter/gamesettings.py`; read by `world/gmst.c`. Every game setting (`GMST`) of the load order, by name: the numbers OpenMW's formulas use and the interface's words ("sGoodbye"), so that mods and translations count. Big-endian: magic `GGMS`, version u16 (1), reserved u16, how many (u32), the texts' size (u32); then 12 bytes each, sorted by the 32-bit hash of the name (FNV-1a, ASCII letters lowercased): the hash, its type (`s`, `i` or `f`, u8), 3 reserved bytes, and its value (an s32, an f32, or a text's offset in the texts); then the texts, NUL-terminated.

## `pack/fontcolors.txt`: text colours

Written by `pack build` (`tools/converter/font.py`, `font_colors`) from Morrowind.ini's `[FontColor]` values (OpenMW's defaults for those it lacks); read by `ui/uitext.c`. A line a colour, its name without `color_` (`normal`, `normal_over`, `header`...), a tab, and its red, green and blue, 0 to 255, separated by spaces: `normal	202 165 96`. The converter reads each value as OpenMW's `replaceTag` does.

## `pack/globals.txt`: global variables

Written by `tools/converter/scripts.py`; read by `world/globals.c`. A line a global (GLOB record), tab-separated: its name, its type (`s`, `l` or `f`) and its starting value. OpenMW reads FLTV as a float; for a short or long, the converter converts it as OpenMW's `floatCast` does (through a 32-bit integer, its lowest value if out of range; a short then keeps the low 16 bits: 40000 starts as -25536).

## `.pak`: pack

Written by `guarconv pack build` (`tools/converter/pack.py`); read by `core/pack.c`. Every converted file in one file, so the Wii doesn't search FAT folders or make many small reads. The engine reads the header and index once, then finds any file with a binary search and reads it with one seek.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | Magic `GPAK` |
| 4 | 2 | Version: 1 |
| 6 | 2 | Reserved, zero |
| 8 | 4 | Number of files |
| 12 | 4 | Index offset (32: right after the header) |
| 16 | 4 | Names offset |
| 20 | 4 | Names size |
| 24 | 4 | Offset of the first file's data |
| 28 | 4 | Reserved, zero |

**Index:** one 16-byte entry per file, sorted by hash: the 64-bit hash of the name (u64), the file's offset (u32), and its size (u32).

**Names:** the files' names in index order, each followed by a NUL. The engine doesn't need them; they're for listing (`guarconv pack list`) and debugging.

**Data:** each file starts on a 32-byte boundary, so textures and display lists can be used where they're loaded. A pack is at most 2 GB, since the Wii's `fseek` takes a 32-bit signed offset.

**Names and the hash:** files are named like paths in the data folder: `meshes/o/contain_barrel_01.gmd`, `textures/tx_wood_brown_posts_02.gtx`. Before hashing, `\` becomes `/`, ASCII letters are lowercased, and leading slashes are dropped. The hash is 64-bit FNV-1a over the name's bytes (offset basis `0xcbf29ce484222325`, prime `0x100000001b3`). The converter refuses to write two names with the same hash.

**Special files:**

- `pack/info.txt`: what built the pack: date, converter version, profile, content files, archives, and counts. The console command `pack` shows it.
- `pack/models.txt`: every model in the pack, one per line, for the model viewer.
- `pack/cells.txt`: every cell in the pack (see `.gcl` above): those with something to draw or a script to run.
- `pack/extnames.txt`: the names scripts see (GetPCCell, as OpenMW's World::getCellName) for the exterior cells that have no `.gcl` (only land or sea there): a line `default`, a tab and sDefaultCellname, for any exterior not listed; then one line per such cell whose name isn't that: x, a tab, y, a tab and its name (its region's). Windows-1252; the Wii reads it once at start-up and keeps it.
- `pack/actors.txt`: what the player is made of, a line each (read by `scene/player.c`): `player <x> <y> <z>`, the collision box's half extents (`base_anim.nif`'s "Bounding Box"); `eye <neck x y z> <eye x y z>`, the first-person eye and the neck joint it turns about, from the feet (x right, y forward, z up), scaled by the race's height (`tools/converter/firstperson.py`); `gmst <name> <value>`, a game setting movement or the AI (`scene/actors.c`) uses. A line the Wii doesn't know is skipped.
- `pack/gmst.bin`: the game's settings; `pack/items.bin`: its items and who starts with them (see above for both); `dialogue/*`: what people say, and the quests (see "Dialogue" above).
- `anims/*.gan`: the animation sets actors share (see `.gan` above).
- `terrain/<x>,<y>.gtr`: each exterior cell's land (see `.gtr` above).
- `fonts/default.gfn`, `fonts/scroll.gfn`: the game's fonts (see `.gfn` above), when the data has them.
- `fonts/menu/*.gfn`: the menus' fonts, the choices of `ui.font` (see `.gfn` above): the game's three when the data has them, and the three free ones always.
- `scripts/<id>.gsc`: each compiled script (see `.gsc` above); `pack/globals.txt`: the global variables.
- `pack/startscripts.txt`: the global scripts a new game starts, a line each: `main` (OpenMW's `GlobalScripts::addStartup` starts it whatever the data), then each start script (`SSCR`'s `NAME`), once each whatever its case.
- `pack/startedscripts.txt`: the compiled scripts the start scripts name in a string, and those they name in turn, a line each: what `StartScript` brings in on a game's first frame. The Wii reads them at start-up (`tools/converter/scripts.py`, `script/localscripts.c`). Empty when there are none.
- `pack/scriptids.bin`: what the Wii's console compiler asks the game, as OpenMW's CompilerContext answers it: every ID a script can name (the records of the types `isId` searches, and the scripts), with the script each carries, for other scripts' variables. Big-endian: `GSID`, version u16 (1), reserved u16, number of IDs u32, size of the names u32; then for each ID, sorted by hash, the hash of its name (u64: 64-bit FNV-1a over its Windows-1252 bytes with ASCII letters lowercased, `\` as `/`, leading slashes dropped, as `pack_hash`) and its script (u32: the offset of the script's name in the names, `0x7FFFFFFF` for none; the top bit set when the ID is itself a script); then the scripts' names, NUL-terminated, each once.
- `pack/farrefs.bin`: the placed objects scripts name, wherever they are, for explicit references outside the active cells (OpenMW's World::searchPtr looks in any cell; `tools/converter/farrefs.py`, `script/farrefs.c`): every placed object (not deleted) whose ID appears in a script's text (the scripts' and the dialogue responses' results, INFO BNAM), as a word or between quotes. Big-endian: `GFAR`, version u16 (1), reserved u16, count u32, size of the names u32; then 48 bytes an object, sorted by the hash of its ID (32-bit FNV-1a, ASCII lowercased, as `scriptlocals_hash`) and then in the load order's order (by the file that placed it, then its number in that file; the first is the one found): the hash u32, its number u32 and file u16 (its identity in the world state), flags u16 (1 an actor, 2 in an interior), position 3 × f32, rotation 3 × f32, scale f32, its cell's name's offset u32 (an interior's name, or `x,y`) and its ID's offset u32, in the names; then the names, NUL-terminated.
- `pack/farparts.bin`: the creatures and people scripts send somewhere by name (`"someone"->PositionCell`; the scripts' and the dialogue responses' results), each with their part of their own cell's file, so that they can be brought to life where they're sent while their cell isn't loaded (`tools/converter/farparts.py`, `world/farparts.c`; the game has 57, 31 KB). Big-endian: `GFPT`, version u16 (1), reserved u16, count u32; then 24 bytes each, sorted by the file that placed them and their number in it: the number u32 and file u16 (their identity in the world state), flags u16 (1 their cell is an interior), its x and y (2 × s16; 0 for an interior), its name's offset in the names u32 (empty outside), and their part's offset in the file and size (2 × u32; 1,408 bytes at most); then the names, NUL-terminated; then the parts, on 4-byte boundaries: each a [`.gcl`](#gcl-cell) with one object in it, without lights or water, as `scene/cellpart.c` writes for those whose cell is loaded.
- `pack/functions.txt`: the game's functions OpenMW's compiler knows (`scriptc --functions`), a line per opcode, tab-separated: the segment (3 or 5), the opcode (hexadecimal, `0x2000317`) and the function's name as the compiler knows it (lowercase); a function with an explicit reference has a line for each opcode. For an instruction (which leaves no value), a fourth column: how many values it takes from the stack, besides optional ones, so that a dialogue response's result can go on past one the Wii doesn't have. Sorted by segment and opcode. The Wii names the function a script stops at when it doesn't have it (`script/scriptnames.c`). Written when the pack has compiled scripts.

The converter writes `<name>.tmp` and renames it only when the pack is complete, so a failed build leaves no half-written pack.

## `.gws`: world state

Written and read by `world/worldstate.c` (`worldstate_write`, `worldstate_read`); for now only by the debug `ws save` and `ws load`, as `saves/world.gws` on the data drive. Saved games will carry it (Phase 10), with the load order's file names, so the file numbers can be matched up when the load order changes. Big-endian. Header (12 bytes): magic `GWST`, version u16 (2; version 1's scales of creatures and NPCs had their record's or race's in them, so it's refused), reserved u16, number of objects u32. Then 48 bytes per changed object: its number u32 and file u16 (as in a cell's identities), flags u16 (1 disabled, 2 deleted, 4 moved, 8 moved to another cell, so gone from its own; 16 turned by a script, which OpenMW draws in its inverse order: about -X, then -Y, then -Z), then where a moved object is: position (3 f32), rotation in radians as a reference's `DATA` has it (3 f32), scale f32 (the reference's own, as GetScale says), and, for an actor that has walked (flag 32), where it wanders from: 3 f32, zeros for others.

### Orders

After the world state in the same file (`world/orders.c`): what actors are at, when that isn't how their record begins, or they follow someone (who began first isn't kept: as in OpenMW, a loaded world counts anew). Big-endian: magic `GWSO`, version u16 (1), reserved u16, count u32; then 148 bytes an actor: its number u32 and file u16; flags u8 (1 a script told it, 2 it has seen whom it follows, 4 the script's package repeats, 8 only its Hello setting is known: it's as its record begins); of its own packages, whose turn it is (u8) and which are over for good (u16, a bit each); then the script's package: its kind (s8: -1 none left, 0 wander, 1 travel, 2 escort, 3 follow), a reserved byte, the chances of `idle2` to `idle9` (8 × u8), how far it wanders (s32), its hours and the hours left of what it's at (2 × f32), the place (3 × f32), whom it's about (33 bytes, NUL-terminated), the interior the place is in (65 bytes), its Hello setting (255 at most) plus 1 if a script gave it one (u16) and 4 reserved bytes.

### Away

After the orders (`world/away.c`): the creatures and people that have left the cell that placed them. Big-endian: magic `GWSA`, version u16 (1), reserved u16, count u32; then for each: its number u32 and file u16, the size of its part of its cell's file u16; its own cell and the one it's in (134 bytes each: 1 for an interior u16, an exterior's x and y as s16, an interior's name in 128 bytes, NUL-terminated); then that part: a [`.gcl`](#gcl-cell) with one placed object, as `scene/cellpart.c` writes it (its model, its ID, its script, its body and its packages). Where it is in that cell is the world state's. One whose part can't be read, or whose model isn't in the pack any more (a person's is named after their looks), is dropped: its own cell has it, where that placed it.

### Relations

After those away (`world/relations.c`): what's between the player and each person or creature something has happened with. Big-endian: magic `GWSR`, version u16 (1), reserved u16, count u32; then 10 bytes each: its number u32 and file u16, how much it likes the player of its own accord (s16: OpenMW's base disposition, before race, factions and fame), and flags u16 (1 they've talked, 2 that number counts: otherwise it's as the record says).

### Journal

After the relations (`game/journal.c`): what the player has come to know. Everything is by its ID's hash, so a save holds after the pack is built again; what the new pack hasn't any more is left out. Big-endian: magic `GWSJ`, version u16 (2), reserved u16; how many quests have begun, entries are written, topics are known and answers heard (4 × u32). Then 12 bytes a quest: its ID's 32-bit hash, how far it is (s32), whether it's over (u32). 20 bytes an entry, in the order they were written: its quest's and its own ID's hashes (2 × u32), the days since the game began (s32), the month and the day (2 × u8), a reserved u16, and the first half of the 64-bit hash of whom the script ran on, for an entry that names them (u32; version 1, still read, hasn't this). 8 bytes a topic: its ID's 64-bit hash. 16 bytes an answer: the first halves of its topic's ID's and its speaker's ID's 64-bit hashes, first and third; second, its response's ID's 32-bit hash; and last, that of what the speaker is called, which `ClearInfoActor` goes by.

### What people have

Last (`world/itemstore.c`): the things of the player and of whoever a script has given something or taken it from. Everyone else has what their record says, so they aren't here. Items, lists and holders are by their IDs' 64-bit hashes, and what the pack hasn't any more is left out. Big-endian: magic `GWSI`, version u16 (1), reserved u16; the seed that decides what comes of random lists for those who aren't here and the state of the dice for what scripts give (2 × u32); how many holders and how many stacks (2 × u32). Then for each holder 20 bytes: its number u32 and file u16 (0 for the player, and for a record), what it is (u8: 0 the player, 1 a placed person or creature, 2 a record, whose things everyone of it has who isn't here themselves), 0 (u8), its ID's hash (u64) and how many stacks (u32); and 12 bytes a stack, in the order they came: the item's hash (u64; in a record it can be a list's) and how many (s32; below 0 a shop's).

## Screenshots: PNG

Written by `gfx/screenshot.c` on the Wii as ordinary PNG files, `guar/screenshots/shot-NNN.png` on the data drive (the first number that's free): 8-bit RGB, not interlaced, the TV picture stretched to the shape it's shown at (853 × 480 widescreen, 640 × 480 at 4:3), with why it was taken (`shot`, `F12`, where `perf` measured, a script's label) in a `tEXt` chunk with the keyword `Description`. The encoder (`core/pngwrite.c`) picks each row's filter and deflates with fixed Huffman codes, so the files are larger than an image editor's but open anywhere. `tools/converter/shots.py` (run by `make sdlog`) moves them to the PC. Builds before them wrote raw YUV pictures into `logs/shots.bin` (the `.gsh` format, gone); `shots.py` removes that file.

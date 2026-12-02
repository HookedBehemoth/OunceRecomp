# Terrain ports: where the inputs come from

Marks: C read from the code, I inferred, U unknown.

## Node resource slots and the tscb file types

A node's resource of slot s is `node->resources[popcount(node->resource_mask & ~(-1 << s))]`. The slot of a file
type comes from the scene's texture descriptor list (scene +0x80; the drawer reads the same list as S+0x80 / +0x88).
The rule is ported in resource_slots.{h,cpp} (tests/terrain_resource_slots):

1. A file type word t has the kind `rotl8((t >> 8) & 0xff, 3)` (C: tera_scene_load_tscb 0x80a35250..0x80a35274 for
   the scene's types, f_808fa230 0x808fa260..0x808fa270 for an area's file records). Kind 7 means none.
2. tera_scene_load_tscb empties the list. Then, for each file type record in the tscb's order (header +0x30 count,
   +0x70 table), it gets or adds the descriptor of that kind (f_80a36390). A new descriptor's slot is the list count
   before the add (C).
3. Each area's node gets its resources through f_80a364e0: bit `slot` of +0x0c for each record whose kind has a
   descriptor, and the array +0x10 packed in slot order, ending in 0 (C).

All 25 TerrainArc/*.tscb list the same six types in the same order (C: read from the files), so the slots are:

| Slot | tscb type | Kind | Name / extension / resource class | Bind k (draw_deformable_model) | Mark |
|---|---|---|---|---|---|
| 0 | 0x0000 | 0x00 | height / hght / HeightMapResource | k=0 (kind 0, the record's own node) | C |
| 1 | 0x0100 | 0x08 | normal / norm / NormalMapResource (dependency: type 0x0000) | k=2 (kind 8, extras[0]) | C |
| 2 | 0x2000 | 0x01 | material / mate / MaterialMapResource | k=3 (kind 1, extras[1]) | C |
| 3 | 0x5100 | 0x8a | bake_ao / bake_ao.extm / none | k=6 (kind [g_84ca7c40], extras[2]) | C |
| 4 | 0x5200 | 0x92 | bake_gi / bake_gi.extm / none | k=7 (kind [g_84ca7c48], extras[3]) | C |
| 5 | 0x5300 | 0x9a | custom / custom.extm / none | k=8 (kind [g_84ca7c38], extras[4]) | C |

The three kind globals are GOT pointers into constant bytes: [g_84ca7c40] = 0x84d61f80 holds 0x8a,
[g_84ca7c48] = 0x84d61f81 holds 0x92, and [g_84ca7c38] = 0x84d61f82 holds 0x9a. There are no stores to them (C: every
reference is a load). The default descriptor [g_84cac5c8] = g_84eb0920 has kind 7 and slot 0xff (f_81145ff0, C).

Other descriptor fields set from the type record (tera_scene_load_tscb 0x80a352a4..0x80a3567c, C):

- +2 the texel count (record +0x10, 256), +4 the border (+0x14, 2), +5 the format (f_80a34dd0 of +0x20);
- +6 the flag word: the mip count from +0x1c, the array bits from +0x18, and the +0x50 bits;
- +10..+12 the dependency kinds (+0x30 count, +0x34 words), +0x0d.. their slots;
- +0x38 the resource type object made by tera_resource_create from the class name at +0x6c.

f_802320b0 names the descriptors of kind 1 and [g_84ca7c38] with its +0x48 string, and those of [g_84ca7c40] and
[g_84ca7c48] with its +0x50 string (descriptor +0x80). These are I: the area file's variant, such as ".child".

## The normal map's mip levels

texture_mip_chain_draw 0x809f13a0, type 1, draws level l with f_809f1bf0. The draw uses agl_common's "texture"
program, variation 2 (ENABLE_TEXTURE_LOD). It takes one `textureLod(level l - 1)` bilinear tap at the destination
texel's centre, with the LOD clamped to l - 1 and the edges clamped (C, normalmap_draw.h). Nothing beyond the fullscreen
draw computes.

## The normal map's s

NormalMapResource +8 is 8.0. f_82ee2d80 stores the constant into scene +0x2c (0x82ee379c) and copies it into the type
objects. tera_scene_load_tscb copies scene +0x2c into the types it makes (0x80a35a58..). The details are in
normalmap_draw.h (C; the call order is I).

## The height bounds (selection input: TeraResourceData +0x4d8.., TeraResource +0x1c / +0x1e)

There are no precomputed bounds in the files: they are computed at load from the R32F CPU copy (TARB part +0x1c,
260 x 260). Ported in height_bounds.{h,cpp} (tests/terrain_height_bounds).

| Field | Writer | Value (OoT: n 256, b 2, format 0x14) | Mark |
|---|---|---|---|
| type +0x08..+0x40 (level offsets), descriptor +0x20 / +0x24 (align, size) | f_83a71270 (HeightMapResource vfunc +0x48) from f_80a33220 | 8 levels, 128^2 .. 1^2 texels x 4; size 87380 | C |
| data +0x4c0 / +0x4c8 / +0x4d0 | f_802fa070 | the CPU texels, the pyramid, descriptor +0x1c | C |
| data +0x4d8 (byte: ground_select's `bounds_layer_count`) | f_802fa070 <- f_802fa780 header +0 | the layer count, ((desc +6 >> 12) & 7) + 1, never 0 (every TeraResource vtable's +0x30 is f_802fa780 or f_802fa900): tera_ground_node_test's bias (ldrb; csel eq at 0x807fb25c..0x807fb278: level 0's +0x08, its byte size) is never taken | C |
| data +0x4d9 / +0x4da | f_802fa070 <- f_802fa900 header +1 / +2 | the level count 9, the level mask 0x1ff | C |
| data +0x4e0 (level 0) | f_802fa780 | the CPU texels: 260 x 260, format 0x14, stride 4, scale 256, offsets 2 / 256 | C |
| data +0x500.. (levels 1..8) | f_802fa900 | the pyramid levels: format 0x15, stride 4, dims n >> k, offsets 0 | C |
| the pyramid texels {u16 max, u16 min} | f_83a71300 (vfunc +0x50) from terrain_tile_load 0x80c17688, and for polished tiles from terrain_polish_readback 0x83a6d364 via f_83a6fec0 (the descriptor +0x38 type's vfunc +0x50, x1 = data +0x4c8, x3 = data +0x4c0) | level 0: the 3 x 3 CPU texels at (b + 2x, b + 2y), clamped to 0..1, x 65535; above: 2 x 2 max / min | C |
| TeraResource +0x1c / +0x1e | f_83a72dc0 (vfunc +0xa0) from tera_area_file_resource 0x808fa364 | floor / ceil of the area file record's +0x20 / +0x24 x 2^14, int16 saturated | C |
| the same, widened | f_83a72a40 (vfunc +0x78) | the pyramid top and the four children's ranges | C (caller U: no bl / b; a whole-image scan of vfunc +0x78 calls finds no (type, node, desc, job) site) |

## The LOD ranges (selection input: view +0x44, each stage's vfunc +0x20)

Ported in view_ranges.{h,cpp} (tests/terrain_view_ranges). The ranges block: r[0] the base, r[1] the leaf size, 16
(start, end) pairs at r + 8 = f x r[0] x the ratios.

| Input | Source | OoT value | Mark |
|---|---|---|---|
| r[0] | tera_view_set_size 0x80a3a2d0: 2 x S+0x20 x S+0x24 (view and every stage); tera_scene_view_setup scales the Ground stage's by f11 | 2 x root size x world scale | C |
| r[1] | tera_view_set_size's size (> 0 only, NaN kept: b.le); 16 from tera_scene_view_setup, 0 from tera_scene_load_tscb and f_83a793f0; tera_scene_view_setup: the Ground stage's = 16 | 16 | C |
| m (the split) | view +0x3c, tera_view_init 0x80a39ff0 | 0.7 | C |
| h | constant 0.5 in all four callers of tera_lod_ratios | 0.5 | C |
| f | 1 for the view's own; view +0x55c for the stages (tera_view_init: 1; tera_view_update 0x80a3bbd0 from tera_scene_view_update 0x80a3ba20) | 1 (rewrites: the caller's s0, U) | C |
| the ratios | tera_lod_ratios 0x80a3c0d0: end_k = h^k, start_15 = 0, start_k = fma(end_k - start_k+1, m, start_k+1) | | C |
| the grid meshes, g_84d66840, view +0x5a0 | tera_view_set_size / tera_view_ranges_update: tera_view_meshes_select(r = {4, 8, 16, 32, 64}[b view+0xc], else 16), b view+0xc, \|= 0x20 (arg bit 0 clear: only \|= 0x10) | | C |

## The texture format table (g_83f47b44)

95 rows of 21 bytes (formats 0x00..0x5e), ported as a constant equal to the image's bytes (texture_format.{h,cpp},
tests/terrain_texture_format). The engine indexes it inline (g_83f47b44 + 21 x format, 64-bit, the format zero-
extended). Terrain readers: +0x08 the texel stride (tera_cpu_image_header, f_80a33220), +0x0a block-compressed (the
normal map's temporary target), +0x0d bit 0 float texels (tera_ground_node_test, f_80a3c690). hr/terrain_port.cpp's
stub `tera_texture_format_info` should return `reinterpret_cast<const uint8_t*>(tera_texture_format_entry(format))`.

## The node tree the selection walks (tera_ground_select / tera_ground_node_test)

| Input | Writer | Kind | Mark |
|---|---|---|---|
| the nodes, children, parents | tera_scene_load_tscb: per area record with data, f_80a36910(scene, heap, position, size) gets or creates the node (the root doubled through f_83a6a4e0, new nodes linked by f_80a36ff0); libs tera::ReadSceneFile (tera_SceneFile.cpp, tera_NodeTree.cpp; test terrain_scene_file) | file data, game state | C |
| the node's name / crc (+0x40 / +0x4b / +0x4c) | f_80a36ff0 ("%X%X%08X" of lz, depth, path; ~crc32), then tera_scene_load_tscb overwrites with the record's +0x60 name and its crc | computed (node_init.cpp) | C |
| kHasData (+0 bit 7) | tera_scene_load_tscb: the record's +0x40 byte; f_80a36ff0 sets it on every created node | file data | C |
| level (+0 low nibble), path (+8), id (+2), scene +7 / +0x1e48 / +0x50 table / +0x60 list | f_80a33720 after the load (node_ids.cpp) | computed | C |
| serial (+4 low 30 bits) | f_80a36ff0 from the scene counter +0x2db4 (the creation order) | game state (file order) | C |
| the residency bitsets (residency +0 / +8, double-buffered by +0x448 bit 1) | f_80a3b500 (from f_80a3bd70 under tera_view_update): copy or clear, then the functor f_808c3880 / f_808c3990 fills the current one (node_residency.cpp); the old / new diff requests and drops resources (f_80a3b380 / f_80a3b210 / f_80a3a6a0: streaming); f_80a3a420 clears both | computed from the view and the eye | C |
| a resource's readiness (+8 data, +0x14 bit 2, +0x18 state) | the stream manager [g_84eb0cf8] + 0x80 (f_83ac87d0, f_83ac8310, f_83ac9fd0; in libs: tera_Stream.cpp, tera_StreamJobs.cpp, tera_StreamLoad.cpp, tera_StreamAlloc.cpp, tera_TileLoad.cpp; the heaps' own functions are only declared); +0x14's upper half counts requests (f_80a3b380 / f_80a3b210); f_80a34820 sets state 0x40000000 at teardown | streaming state, handed over from captures | C (the atomic writers not traced) |

The caller of f_83a72a40 (HeightMapResource vfunc +0x78, slots 0x84c77048 / 0x84c77130 / 0x84c779e0) stays U: no
bl / b; no `ldr #0x78` followed by `blr` within 12 instructions in 0x808f..0x8096, 0x80a3, 0x80c1, 0x80d7 and
0x83a6..0x83ad matches a (type, node, descriptor, job) call; no pointer-to-member constant 0x79 in those ranges; the
f_83a6aa00 visitors do not call it.

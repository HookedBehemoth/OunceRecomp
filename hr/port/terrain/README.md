# Terrain ports: where the inputs come from

Marks: C read from the code, I inferred, U unknown.

## Node resource slots and the tscb file types

A node's resource of slot s is `node->resources[popcount(node->resource_mask & ~(-1 << s))]`. The slot of a file
type comes from the scene's texture descriptor list (scene +0x80; the drawer reads the same list as S+0x80 / +0x88).
The rule is ported in resource_slots.{h,cpp} (tests/terrain_resource_slots):

1. A file type word t has the kind `rotl8((t >> 8) & 0xff, 3)` (C: tera_scene_load_tscb 0x80a35250..0x80a35268 for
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

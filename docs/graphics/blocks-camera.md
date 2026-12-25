# Camera and shape blocks: values whose source is open

The blocks `gsys_context` (c3), `gsys_shape` (c4), `gsys_skeleton` and `gsys_scene_material` (c7) are laid out in
[`tools/dump/block_layouts.json`](../../tools/dump/block_layouts.json), with each member's writer and captured words.
How blocks are built is in [agl](../../libs/docs/agl.md). The camera members are `gsys_View.h` (`ViewBlock*`,
`WriteViewCameraMembers`) and [gsys: the frame](../../libs/docs/gsys-frame.md); the shape words are in
[gsys: models](../../libs/docs/gsys-models.md).

Marks: C = read in the code or the bytes; I = inferred; U = unknown.

## Recipe: recover a block's layout

1. Find the calls of `ubo_object_init` and `ubo_object_add_member` 0x80c56e10 (type, count, bytes, align); the types are
   in [agl](../../libs/docs/agl.md#uniform-blocks).
2. A writer finds member i in a table: 12 bytes per entry {u32 count, u32 offset, u16 words, u8, u8 type}, so
   `ldr wN, [table, #4+12*i]` names the member it writes.

The camera block's layout: `ubo_context_layout_init` 0x80c57410 (13,552 bytes declared, 13,568 bound). The block is at
view+0x3e0 (views at pipeline `[+0x18]`, 0x480 bytes each): +0x3f0 the member table, +0x3f8 the copy's CPU address,
+0x42a the copy index in its high nibble (two copies, 0x3500 apart).

## The camera block

**Captures and the frame's c3.** The back end may replay a list before the game finished that frame's copy:
`job_scheduler` (m3, m15) and `ubo_view_camera_write` (m21, layer step 1) run after it. The copy is reused every second
frame, so a read at the replay shows two presents earlier. hr.compare reads the blocks when their list is submitted
(`libs/src/vk/vk_fence.cpp` fence_claim), after those writers. Kokiri p1100 (run m21lag0b): the drawn c3 equals the
engine's block word for word.

**Other writers of c3** (C): `ubo_target_size_write` 0x8360e0a0 and `f_8035d6a0` m2; `ubo_view_pool_write` 0x80354ac0 m0
and m18 for views with an explicit view and projection; `ubo_shadow_cascade_write` 0x80425950 m7, m8, m9, m11, m25;
`ubo_projection_tex_write` 0x80426710 m5, m6; `ubo_cube_decode_write` 0x836206d0 m12; `f_8007b3c0` m19
(STOPGAP(m19-default), [palette-chain](palette-chain.md)); `f_8049a790` m25.

Members libs does not describe yet:

- m10 = `[+0xe24], [+0xe28]` ((0, 0) Sage, (80, 0) Kokiri); m11 64 bytes from `[+0xda0]`. No Model stage reads them.
- STOPGAP(m20-zero): m20 has no writer found. Captured {1/w, 1/h', 1, 1, 1, h'/h, 0, 1}, h' = 1088.

### Recipe: the shape block's world offset

The code is in [gsys: models](../../libs/docs/gsys-models.md) (the world offset). The HF models with bit 7, i.e. no
GameActorInfo IsBakeCaster: DrawBridge_A_01, HidingHoleCover_A_01, LonLon_FieldProp_A_30, Obj_Kokiri_Signboard_A_01,
Obj_Tree_A_01, Land_HrlField_Tree_A_01, FarWheat, ShadowBoard_A_01. Land_HrlField_FarMountain_A_01 has IsBakeCaster and
IsFarActor, so it does not get it. The actor name decides: the model Land_HrlField_StoneSignBoard_A_01 belongs to the
actor Obj_HrlField_StoneSignBoard_A_01, whose row has IsBakeCaster, so its offset is 0.

### Recipe: a texsrt material param as a matrix

In [g3d](../../libs/docs/g3d.md). The clocks are in [frame](../../libs/docs/gsys-frame.md), the scale, seed and wind
words in [models](../../libs/docs/gsys-models.md).

## Other shape and material words

- c4 +0x34: `shape_block_lod_seed_write` 0x800a9540 writes it from the hash word at slot+8 of the placement slot, which
  `f_805cf0e0` fills at banc load (`f_805d26b0` prints the u64 slot+0x88 in decimal). Check value: HF adult
  h20b0454baefc00e5 → u = 0xc50c8429, 0.76972223.
- c5 +0x35c `p_world_wind_affect_ratio` and a second wind word (I: `p_local_wind_intensity`): `gsys::UpdateModelWind`.

## Open questions

- m13, m17 (zeroed), m24, most of m25; m4 was not checked by bytes (both cameras stood still).
- m7's form (cascade[i] × inverse(view)); which of the view's 4×4s is jittered under TAA.
- c7's writers `f_814f2c80`, `f_80680730`, `f_80075d40` are not read. Kokiri's ambient intensities are 3.772 (Sage Room
  1).

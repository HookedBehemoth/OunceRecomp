# Camera block: writers the zoo does not reproduce

The camera block `gsys_context` (c3), the shape block `gsys_shape` (c4), the skeleton palette `gsys_skeleton` and the
per-view block `gsys_scene_material` (c7) are laid out in
[`tools/dump/block_layouts.json`](../../tools/dump/block_layouts.json), with each member's writer and the captured
reference words. The zoo generates its offsets from that file (`hr/gen_layouts.py`) and fills the blocks in
`hr/scene_inputs.cpp` and `hr/model.cpp`. This page gives how to add a block to the JSON, the game's
writers in frame order, the members the zoo fills with neutral or captured values, and open questions.

Marks: C = read in the code or the bytes; W = writer read, no shader check; I = inferred; U = unknown.

## Recipe: recover a block's layout

The engine builds each block as an `agl::UniformBlock` with a member list (C):

1. `ubo_object_init(block, n)` makes the list.
2. `ubo_object_add_member(block, type, count, bytes, align)` 0x80c56e10 appends one member. Each member aligns to its
   type's alignment (from `g_83f49260`, {words, align} per type), or to `align` for type 0x14 (raw bytes). Arrays are
   std140, with a stride of 4 words. The block's end rounds up to 0x40.
3. A writer finds member i through the block's table: entry i is 12 bytes `{u32 count, u32 offset, u16 words, u8 ..,
   u8 type}`, so `ldr wN, [table, #4+12*i]` names the member it writes.

Type codes: 1 int, 2 uint, 3 float, 4 float2, 5 int2, 6 uint2, 7 float3 (align 16), 8 float4, 0x14 raw (names I).

The camera block's layout function is `ubo_context_layout_init` 0x80c57410, called by `ubo_view_block_templates_init`
0x80c56160: 13,552 bytes declared, 13,568 bound.

## Where the camera block lives (C unless marked)

- The pipeline object (`x0` of `ubo_model_scene_view_write`) holds its views at `[+0x18]`, the count at `[+0x10]`.
  Each view is 0x480 bytes, made by `f_80c5b2b0`.
- The camera block is the UniformBlock at `view+0x3e0`: +0x3f0 the member table, +0x3f8 the current copy's CPU
  address, +0x42a the copy index in its high nibble (two copies, 0x3500 apart).
- View fields the writers read: +0x00 view 3×4; +0x30 inverse view; +0x68 a 4×4 (I: side planes); +0xa8 8 frustum
  corners; +0x108 6 planes; +0x168 / +0x1a8 / +0x1e8 three 4×4 (projection at +0x1a8, inverse at +0x1e8); +0x228
  near, +0x22c far, +0x230 fovy, +0x234 aspect, +0x23c tan(fovy / 2) (I); +0x248 8 bytes; +0x2c8 flags (bit 1
  reversed depth, I); +0x2c9 depth mode; +0x2d8 the light cluster; +0x2e0 the depth grid; +0x2ec a float (2.0);
  +0x468 a mask; +0x470 u64.
- `f_80c5b2b0` defaults: near 1, far 1000, fovy π/4, aspect 16/9, identity 4×4s.
- **Captures and the frame's c3.** The back end replays a list before the game has finished that frame's c3 copy:
  job_scheduler's B693 (m3, m15) and ubo_view_camera_write's m21 copy in layer step 1 run after it. The copy is
  reused every second frame, so a read at the replay holds the copy's contents from two presents earlier.
  - hr.compare reads the draws' uniform blocks when their list is submitted (`renderer/vk_fence.cpp` fence_claim),
    after those writers. In Kokiri p1100 (run m21lag0b) the drawn c3 equals the engine block 3 tagged with the
    fence's own present word for word, including m3 (t = 489/600: dynres_a's advance and B693's store at present
    1100) and m21.
  - The debug.blockdump and debug.ubopeek captures (`verify_hf_batch19`: the blockdump at +0x428 = 1499, the GPU's
    copy at the end of rendering at 1501) were not re-measured.

## Writers in frame order (C)

1. `ubo_model_scene_view_write` 0x80364ee0, once a frame per view: flips the copy, zeroes pipeline +0x180..+0x430, and
   writes the defaults of m14, m16, m19 and m21.
2. `ubo_view_camera_write` 0x806dc520: m0, m1, m18, m21, m22, m23, m24, and m4 = last frame's m0 (this frame's m0 on a
   cut, `w1` bit 0, through `ubo_block_member_copy`). For views after the first it copies m3, m5..m13, m15, m19 and
   m25 from view 0.
3. `ubo_view_pool_write` 0x80354ac0: m0 and m18 for a view with an explicit view and projection (cube and shadow
   captures).
4. Other writers:
   - `ubo_target_size_write` 0x8360e0a0: m2 for every view; `f_8035d6a0` writes m2 for the views it rebuilds, then
     calls `ubo_view_pool_write`.
   - `job_scheduler` (+0x2e6c): m3 and m15.
   - `ubo_shadow_cascade_write` 0x80425950: m7, m8, m9, m11, m25.
   - `ubo_projection_tex_write` 0x80426710: m5, m6.
   - `ubo_cube_decode_write` 0x836206d0: m12.
   - `f_8007b3c0`: m19 (see STOPGAP(m19-default) in [palette-chain.md](palette-chain.md)).
   - `f_8049a790`: m25.

## Members the zoo fills with neutral or captured values

| Member | Zoo value | Game source | To reproduce |
|---|---|---|---|
| m1 +0x28 | −1 (STOPGAP(cam-range-sign)) | −1 when `g_84e9f6c0` == 0, else 1 / (f − n) | read `g_84e9f6c0`'s writer |
| m3 (0x140) | the sample's captured phases, else 0 (implemented: `BlankScene::clocks`) | four clock phases: `job_scheduler` 0x80082c60..0x80082cd8 writes t_i / P_i from `r+0x3bd8 + 8i` (P) and +0x3bdc + 8i (t). Captured (0.527, 0.421, 0.007, 0.635) Sage Room, (0.513, 0.419, 0.007, 0.563) Kokiri | below, "The m3 clocks" |
| m5, m6 (0x230, 0x290) | m6 = 0: projections off (STOPGAP(proj-a-off)) | `ubo_projection_tex_write`: two view → texture 3×4 matrices for `gsys_projection0/1`; captured m6 = (0, 1, 0, 0), rows 0-2 the ShadowClouds projection | [shadows.md](shadows.md), "Recipe: the projection shadows" |
| m10, m11 (0x3b8, 0x3c0) | 0 | m10 = `[+0xe24], [+0xe28]` (captured (0, 0) Sage, (80, 0) Kokiri); m11 = 64 bytes from `[+0xda0]` | not read by Model stages |
| m14 (0x420) | (0, 0) | `{[pipe+8], view index}`: main (0, 0), others (0, 1/5/6/7/248) | per view |
| m18 (0x780) | (0, 2.0) | +0 flags `((m & 0xa) ? 0x40 : 0) \| ((m & 5) != 0) \| ((m >> 4) & 0x3e)`, m = `[pipe+0x5e0] & view[0x468]`; captured 0x14 main, 5 or 4 others | the task stage reads it |
| m20 (0x920) | 0 (STOPGAP(m20-zero)) | no writer found; captured {1/w, 1/h', 1, 1, 1, h'/h, 0, 1}, h' = 1088 | U |
| m21 (0x940) | the default 1×1×1 grid | `ubo_view_camera_write` from `[view+0x2d8]+0x390` (the light cluster); the env cube's views: `ubo_view_pool_write` 0x803552c8, in `env_cube_frame_setup` (the cluster's previous header) | local lights (below) |
| m23 (0xc10) | the default header {1, 1, 1.0, 1.0} | `depth_grid_camera_write` from `[view+0x2e0]`; captured 32×18 | the occlusion depth grid |

### Recipe: the shape block's world offset (c4 +0x40)

The world offset is a per-model split of the root translation into a 10-unit cell origin plus a remainder (C unless
marked):

1. `model_instance_setup` sets model +0x2dc = 0.1 (0x80514f6c). It sets model +0x2fc bit 7 when **no** material
   entry gets flag 0x200, and clears it when one does (0x80514f18..0x80514f4c: bit 7 = 0x80 when `[sp+0x20]` bit 0 is
   clear; `[sp+0x20]` = 1 at 0x80514ba0 / 0x8051528c, next to the two 0x200 stores). The flag goes in
   `[[model+0x78]+0x18]+0x18`, 12 bytes per material, halfword +8. M = `[[material entry]+0x88]` (0x805140d8) is the
   material object; `model_material_shader_setup` 0x8044f420 builds its render state at M+0xd0. An entry gets 0x200
   when any of these holds:
   - `r_nbake_cast_ao` is "true" (`g_84ca9fc8`, the string's only other user is `f_831eeac0`) and the unit has
     IsBakeCaster (+0x88 bit 19) (0x80514940..0x8051494c);
   - the entry's word in `[model+0x38]+8` (0x14 bytes each) has bit 1. Only this branch sets that bit (0x80515af0,
     from M+0x160 bit 1), so it is 0 on a model's first setup;
   - the unit has IsForceEnableStaticDepthShadow (bit 13) or IsFarActor (bit 20): `[sp+0x38]` = +0x88 & 0x102000
     (0x80514070..0x8051408c);
   - IsFarActor again, or M+0x15b == 3 (0x80514970..0x8051497c).

   M+0x15b is render state +0x8b = `f_804556a0(gsys_priority_hint)` (0x80451fdc): none 0, field_ground 1,
   field_wall 2, **vr 3**, player 4, and 5..7 for three more names. M+0x160 is render state +0x90: bit i is set when
   render info i of the table at `g_84c26eb0` is "1" (`model_render_state_from_render_info` 0x80451d60..0x80451ec0).
   The bits are gsys_dynamic_depth_shadow (0), _dynamic_depth_shadow_only (1), _static_depth_shadow (2),
   _static_depth_shadow_only (3), _cube_map (4), _cube_map_only (5), _bake (6), _dynamic_projection (7),
   _dynamic_reflection (8) and _override_shader (9).

   The unit flags come from `model_unit_actor_info_flags`, which reads the row that `actor_info_row_parse` 0x805ca930
   fills. That parser reads keys that only `RSDB/GameActorInfo` has (HorseType, MaxLife, MainRigidBodyLayer, and
   IsBakeCaster at +0x6e), so the row is the GameActorInfo row (C by the keys). `ActorInfo.Product` has no
   IsBakeCaster; GameActorInfo has it on 5069 of its 8363 rows. Of the HF models, these have no GameActorInfo
   IsBakeCaster, and so get bit 7: DrawBridge_A_01, HidingHoleCover_A_01, LonLon_FieldProp_A_30,
   Obj_Kokiri_Signboard_A_01, Obj_Tree_A_01, Land_HrlField_Tree_A_01, FarWheat and ShadowBoard_A_01.
   Land_HrlField_FarMountain_A_01 has IsBakeCaster and IsFarActor, so it does not get bit 7.

   The row is keyed by the **actor** name, not the model (FmdbName) name. For example, the model
   Land_HrlField_StoneSignBoard_A_01 belongs to the actor Obj_HrlField_StoneSignBoard_A_01 (ActorInfo FmdbName). That
   actor's GameActorInfo row has IsBakeCaster, so the model gets offset 0. When the 0xd8-byte record at
   `[[model+0x78]+8]` has no row pointer at +0, `model_unit_actor_info_flags` sets only bits 0 and 0x800 (0x80511c70 →
   0x80511ce0), so there is no IsBakeCaster.
2. `model_world_matrix_set` 0x802ce300 takes the model's 3×4 (`x1`) and scale (`x2`). With bit 7 set and
   c = +0x2dc:
   - i = fcvtzs(T · c) per axis (truncation toward zero), with T the matrix translation.
   - When i differs from the cached +0x2e0..+0x2e8, it stores i there and sets offset +0x2d0..+0x2d8 = (1 / c) · i.
     So the offset is 10 · trunc(T / 10).
   - The root matrix gets the translation T − offset. The function sets bit 0x100, and also bit 0x200 when the offset
     changed.

   With bit 7 clear, the offset is 0 and bits 0x80 and 0x100 are cleared. Bit 0x200 is set if the offset was nonzero.
3. `cull_cpu_shapes` 0x800a2e38..0x800a2e50: when bit 0x200 is set, it copies +0x2d0..+0x2d8 into each shape's block
   member 5 (`world_offset`). The world 3×4 built from the bones carries only the remainder.
   **The second writer: `f_80828170`, per instance.** It writes the world 3×4 of one instance I of the model's instance
   set `[model+0x48]` (see `shadows.md`, "Recipe: instanced models"). I has its source 3×4 at +0x30, its scale at +0x60
   and its flags at +0x86, filled from the actor's placement records by `model_component_models_build` 0x82e78ec0. It takes bit 7 as its 4th
   argument:
   - **Bit 7 set:** it zeroes the world translation (0x808286e0..0x808286e8) and sets +0x86 bit 0x100. Member 5 then
     gets the full translation (+0x3c, +0x4c, +0x5c), via `stp s0, s1` / `str s2` at 0x80828760.
   - **Bit 7 clear:** member 5 is 0 (0x808284f8 / 0x808284fc).

   So an instanced model's world offset is per instance: the instance's own translation (I+0x3c, +0x4c, +0x5c), with
   bit 7 taken from the model. The model's +0x2d0 is not used for it, so a model with +0x2d0 = 0 can still draw with
   nonzero offsets. Which shape blocks take which instance's member 5 is not read.

   `cull_cpu_shapes` calls it for each live instance at 0x8009cb24 with x0 = I, x1 = `[model+0x60]`, x2 = X+0x40,
   s0 = `[model+0x60]`+0xc and w3 = w15 >> 3, where w15 bit 3 is model +0x2fc bit 7 (0x8009c6e8..0x8009c6f4,
   0x8009caf0..0x8009cb1c). It calls it when the instance's +0x86 bit 1 is set, or when bit 0 of the flag word is
   set: `[[model+0x48]+0x70]` bit 0, or model+0x12 & 0x180 (0x8009c334, 0x8009c6a8..0x8009cbf8, branch 0x8009c7c4).
   Otherwise the bit-4 path runs.
   `f_804295a0` (0x8042a0f4) and `f_83b0a9e0` (0x83b0bcf4) also call it with bit 7; `instance_array_init` 0x80827830
   and `f_831e1e80` call it with 0. The HF "all in +0x40" models (Land_HrlField_Tree_A_01, FarWheat, ShadowBoard_A_01) take this path
   (I: that they are instanced models with bit 7 is not checked in a capture).
4. Other readers add the offset back: `cull_cpu_shapes` 0x8009c274 (bit 0x100, the bounds) and `f_800ad910` 0x800ada58
   (bit 0x100, the attached models' position).

The captured offsets fit this: the Kokiri LampPlant at (−30, 120, −60), the Obj_Tree billboard at (−20, 110, −40) and
the Deku web at (0, 90, 0).

### The m3 clocks (c3 +0x140..+0x14c)

C unless marked:

- `dynres_a` 0x8034de6c..0x8034dee4 advances four clocks each frame:
  - step = s0 · `[r+0x3b3c]`, stored at r+0x3b40 (the frame step);
  - each t_i += step, and while P_i > 0 and t_i ≥ P_i, t_i −= P_i (0x8034ebfc..0x8034ec44).
- `job_list_build_b` 0x80c7dbc0 starts all four at P = 120 and t = 0. `f_80dd9190` 0x80dd91a8 then sets
  P = (600, 3600, 216000) for the first three; P3 stays 120. That function is on the procedural env path, and no
  direct caller of it was found.
- So m3 = (T mod 600 / 600, T mod 3600 / 3600, T mod 216000 / 216000, T mod 120 / 120), with T the accumulated step
  since start.
- Both captures fit one T:
  - Kokiri: T ≈ 1508 s.
  - Sage Room: T ≈ 1515.6 s.
- So c3 +0x144 = (T mod 3600) / 3600.

### Other shape and material words read by the plant and web programs

- **c4 +0x34 (`f34`), a per-model random in [0, 1).** `shape_block_lod_seed_write` 0x800a9540 writes
  (float)u · 2⁻³² (the constant 0x2f800000 at 0x800a9580, the convert at 0x800a97c8, the store at 0x800a9864):
  - Its argument x0 holds a count at +0 and an array of 32-byte entries at +8. For entry i, the drawable unit is
    U = `[[x0+8] + 32i + 8]`, and u is the 32-bit word at `[U+0x18]+8` (loaded at 0x800a95d8).
  - U has the layout of an instance in `draw_bind_object_ubo` (see `shadows.md`): +0x10 the buffer record, h +0x84 and
    h +0x88 the ring slot. U is not the cull item.
  - `[U+0x18]` is the placement slot (see `pre-actor.md`), and u = slot+8 = **murmur3_32(the decimal string of the
    placement's banc Hash, seed 0)**. `f_805cf0e0` 0x805cf0e0 writes it (0x805cf110..0x805cf15c): `f_805d26b0`
    formats the u64 slot+0x88 in decimal, with no suffix, and `murmur3_32` hashes that string. It runs at banc load:
    the delegate at +0x50 of the object built in `display_settings_build` (vtable 0x84bb9960, function `[g_84ca4538]`)
    is called by `f_80652490` for each slot. It matches the HF adult sample's per-Hash values (for example
    h20b0454baefc00e5: u = 0xc50c8429, 0.76972223).
  - The same function reads the model's byml parameter `GameModelController_LodStartDistCoef` (default 1.0).
- **c5 +0x35c, `p_world_wind_affect_ratio`, and a second wind word (I: `p_local_wind_intensity`).** Both are
  `gsys_material` shader parameters (+0x35c is member 344, from the archive reflection), initialised from the bfres material or the archive
  default. `model_component_calc` 0x82dfa8a0 then overwrites them per actor, at 0x82dfc08c..0x82dfc2c8. Here a0 is
  the model component, the actor is `[a0+0x18]` and A = `[actor+0x270]`. The block runs when A, `[A+8]`, the model list
  ML (`[A+8]`'s vfunc +0xf8, by default `[[A+8]+0x18]`) and `[[g_84c9e740]+0x1e0]` are all nonzero.
  1. **The ratio's node.** Start at n = `[[a0+0x28]+0x150]`. Stop at n when b`[n+0x69]` bit 0 is set, `[n+0x10]` is
     0, the weak reference r = `[n+0x18]` is null, w`[r+0xc]` != w`[n+0x20]` (a stale generation) or `[r]` is 0.
     Otherwise n' = `[r]`'s vfunc +0 (`[r]`, the type at `g_84ca5b28`), a cast to one class (vtable 0x84994a68);
     continue with n' while it is nonzero. The ratio is f`[n+0x64]` of the last node n.

     n is a `game__component__ChemicalParam` (I: the offsets match its field visitor `chemical_param_fields_visit` 0x82d48ab0, which names +0x64
     GlobalWindAffectRatio with the default 1.0 at `g_83f15318`, +0x60 ExposionWindScae, and passes +0x69 as the
     object's flag byte). The chain is the parameter's `$parent` chain: bit 0 of +0x69 marks an object that holds
     its own values. No ChemicalParam file in the actor packs sets GlobalWindAffectRatio (856 packs name a
     ChemicalParam; 344 of them use NpcDefault), so the ratio before step 2 is 1.0 for every actor.
  2. **The scale.** When D = `[A+0x460]` is nonzero and w`[D+0xa8]` bit 14 is set, the ratio is multiplied by
     f`[D+0x11c4]`.
  3. **The second word** is |v|. v averages the vectors of the elements of a0's list (head `[a0+0x48]`,
     sentinel a0+0x40, link offset w`[a0+0x54]`, 0x82dfb5d0..0x82dfb6cc). For element E = `[link+0x10]`, the record is
     E+0x70 + b`[E+0x261]`·0xf8 (E+0x70 when that byte is above 1) and its vector is at +0x28..+0x30. v is the
     first vector, then v += (w − v) · 0.5 for each next one. With an empty list v is 0.
  4. **The zero gate.** When `[A+0x1b0]` is nonzero and w`[[A+0x1b0]+0x154]` & 2, both values are 0.
  5. **The write.** When the ratio differs from the cache f`[a0+0x15c]` by more than 2⁻²³ (or the cache is NaN),
     `f_809856a0`(ratio, `[[ML+0x28] + 8i]`, the parameter id `[g_84caa238]`) runs for each i < w`[ML+0x20]`, and
     the cache is updated (NaN becomes 0). The second word does the same with the id `[g_84caa228]` and the cache
     a0+0x160.

  Open: the class of the list elements E, and what D and `[A+0x1b0]` are.

### The light cluster grid (m21) for local lights

The fragment stage indexes the storage buffer at its first storage location (`gsys_view_proj_data`, c0 +0x510) (C for
the form, I for the names):

```
tile = (min(z, [+0x18]-1) * [+0x04] + min(y, [+0x00]-1)) * [+0x14] + min(x, [+0x14]-1)
word = tile * [+0x0c] + [+0x08]
```

`+0x2c` and `+0x30` scale the depth slice. The count read from the tile is clamped by env 0x710. The cluster's
producer (`[view+0x2d8]`) is not traced for the main view; the env cube's views get theirs from the manager's init
`f_80c5e790` (view k: cluster k, 0x80c5ea64).

env 0x710 is 1000 (C). It is word +0x500 of the 0x630-byte procedural struct, and the struct's initialiser
`f_80dd8840` stores it (0x80dd89d4..0x80dd89f0). `scene_env_procedural_update` does not write it.

### Recipe: shape user param 1, the model scale (c4 +0x90..+0x9c) (C)

`f_80511d50` 0x80511d50 writes shape user param 1 (`shape_user_param_write` index 1) for every shape of a model
group. `model_probe_point_update` calls it at 0x8050e220 and 0x8050e318 with s = the group's scale at group +0x228
(three floats):

- c4 +0x90, +0x94, +0x98 = s.x, s.y, s.z.
- c4 +0x9c = max(s.x, s.y, s.z). The compare order is: w = s.x > s.z ? s.x : s.z; v = s.y > s.z ? s.y : s.z; when
  s.x <= s.y, w = v.

The group's scale is the one `model_world_matrix_set` receives (I: the placement's Scale; the captured 12.999999
for a scale of 13 says it is not copied bit for bit).

### Recipe: a texsrt material param as a matrix (C)

`f_814ec580` 0x814ec580 converts a texsrt param (u32 mode, then scale.x, scale.y, rotate, translate.x,
translate.y) to six floats. It takes sin and cos from a 256-entry sample table, not from libm:

1. u = (s64)(rotate × 683565248.0f) (`fcvtzs`; the constant is 0x4e22f983). i = (u >> 24) & 0xff.
   f = (u & 0xffffff) / 16777216 (`ucvtf` with 24 fraction bits).
2. The entry E = table + 16·i holds four floats: cos, sin, cos delta, sin delta.
   c = E[0] + f × E[2] and s = E[1] + f × E[3], each one `fmadd`.
3. With p = s × 0.5 − 0.5 (`fmadd`) and q = c × −0.5:
   - out[0] = scale.x × c, out[1] = −(scale.y × s), out[2] = s × scale.x, out[3] = c × scale.y;
   - out[4] = scale.x × ((q − p) − translate.x);
   - out[5] = (q + p + translate.y) × scale.y + 1.

The table is static data of the executable: `[g_84cb4dc8]` = 0x85b711b4, 256 entries of 16 bytes. Its samples are
not exact: cos and sin are scaled by about 1.0000377 (1 / sqrt(cos(π / 256))), except the four axis entries, which
are exact. That formula reproduces 228 of the 256 entries bit for bit, so copy the table from the executable. With
it, rotate = 262° and scale 14.8 give the captured `c003d25e 416a7d39 c16a7d39 c003d25e` (Tree_A_01's billboard,
c5 +0x20..+0x2c), and scale 8 gives Tree_B_02's.

## Open questions

- m3's meaning; m13, m17 (zeroed), m24 and most of m25.
- m4 against m0: both captures had a still camera, so "last frame's m0" is not checked by bytes.
- m7's form (`cascade[i] × inverse(view)`).
- Which of the view's three 4×4s is jittered under TAA: none was in the captures.
- c7 writers `f_814f2c80`, `f_80680730`, `f_80075d40` are not read. Kokiri's diffuse and specular ambient intensities
  are 3.772 (Sage Room 1).

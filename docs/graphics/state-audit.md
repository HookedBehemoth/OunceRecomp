# The fixed-function state audit

The game's draw state in Hyrule Field was compared, draw by draw, with that of the old renderer (hr, deleted at
`526ab61ce`). hr's differences went with it: libs now records the game's own state (`gsys::BindStateClassPlain`,
[gsys: the frame](../../libs/docs/gsys-frame.md)). This page keeps what the game uses, as reference values for checking
libs and the renderer, and the open questions.

Evidence: `verify_hf_probe_P1` at present 1500 (2555 draws) and `verify_hf_state` (2645 draws, with depth bias, depth
clamp, alpha to coverage, topology, stencil, every target's blend and write mask). Scripts: `work/zoo/state_*.py`,
`sys_slots.py`, `swz_*.py`.

## Values the game uses (HF)

- Depth clears 1.0; mask clear (1, 1, 1, 1); water targets 5e4 and 0. The scene colour is not cleared (the sky covers
  it).
- Cull, front face 1, polygon fill, one sample, stencil off, divisors none, window origin upper left, near = −w.
  Viewport and scissor equal the target. No logic op, alpha test, depth bounds or conservative raster.
- Textures: formats are never reinterpreted, views cover whole images, 671 named textures keep their file swizzle.
- Samplers: anisotropy 2, LOD bias −0.5 (materials), compare LEQUAL only, no custom border. `gsys_projection0/1` filter
  min 3 (linear, mipmap NEAREST), mag 1 (linear) in all 807 bindings; the wrap is traced (`f_80cf8f30`: 1 with Repeat,
  else 7), the filter's writer is not.
- Blending: target 0 is SRC_ALPHA / 1−SRC_ALPHA unless the pass says otherwise; 300 draws have a different alpha
  equation (no effect: the scene colour has no alpha). Bloom upsample is ONE / CONSTANT_COLOR.
- Depth clamp: on in 512 draws (cascades, cube faces, two depth passes); off in the 2432² and 1024² shadow maps.
- Strips (277 draws, 116 with restart) and points (2 draws).
- The scene colour and its half copy `gsys_color_buffer` are R11G11B10F; alpha reads 1. This GPU rounds down when storing
  that format (I).

## The depth bias (constant, clamp, slope)

| Pass | Draws | Bias |
|---|---|---|
| Cascade 0 | 51 | (6, 0, 7); see [shadows](shadows.md#the-depth-bias) |
| Cascades 1 and 2 | 325 | on, (0, 0, 0) |
| 2432² and 1024² maps | 19 of 20 | (0.2, 0, 7) |
| 1024² | 1 | (100000, 0, 5) |
| Main pass, fs 9c0cc728 (`Player_Child_Eyeshadow_01`) | 1 | (−5, 0, −0.5) |
| Depth-only 1920×1080 and 960×540, fs 8c76bc51, 3654588c | 11 | (−5, 0, −0.5) |

Parameters: `game::gfx::PolygonOffset` (reflected by `f_82d7c800`, `f_82d7c940`, `f_82d7dcb0`; type name 0x83d0717e). A
water draw's −0.5 is its LOD bias. The coarse static map's bias: `STOPGAP(static-bias)`.

## RE-1: opaque materials the game draws blended

| fs | Draws | Game state |
|---|---|---|
| d938c0e6665734cb | eye inners of `Npc_Hylia_MU_*`, `Npc_Zora_ZN_001` | SRC_ALPHA / 1−SRC_ALPHA, write, LEQUAL |
| e0079929c149f5ea | `Land_HrlField_ReductionCliff_A_01`, `SoftEdge_RN1` (opaque, blend none, `gsys_gbuffer_after_fx` 1) | the same |
| c14f609780b8eec2 | `Land_HrlField_CastleGate_A_01` `Mt_Land_Hrlcastle_BlackFade`, `..._HidingHoleJoint_A_04` `Mt_FadeBlack1` | the same |
| c06a1c7c902a60fe | `Enemy_Tektite_Blue` `Eye_Outer` / `Mt_Lens` | ONE / ONE, write, LEQUAL |

The state is built per draw (`BindStateClassPlain`). The four draws sit in job lists of their own (260998, 261004,
261006) with call chains 80089640 / 800790c8 → 80085ea4 → 8008154c, apart from the main opaque list (I: a separate chunk
or pass of the queue). Blend on is the job's default table on a class with `c & 6`; ONE / ONE is a material table
(mode 2 or 5). Depth write with blend needs the job's flag bit 2, or mode 5 with `gsys_depth_test_write`.

The class byte `MaterialSetEntry::stateClass` is the material resource's +0x158 (`gsys::ModelUnit::SetupMaterialOwn`,
`gsys_ModelMaterialSet.cpp`). Open (U): who sets the job flags. Run request A22 ([run-requests](run-requests.md)).

## RE-2: the mask target's local depth shadows

Answered in [shadows](shadows.md#local-depth-shadows-the-lights-values-and-the-resolve-shader): the maps belong to the
lights of the local shadow manager. fs da501c0f draws the foliage shadow from the 2432² map, c04435cb the 1024² one:
write mask G | B, blend MIN, depth GEQUAL, cull front. The casters of the 2432² map include `Foliage_Turf_Alb` (fs
91d8621e, d7fb6538).

## RE-4: the view's system slots

The view's slot table T: slot s's texture object at T+0x20+8s, a dirty byte at T+0x188+0x10s. Names are the order of
table 0x84c274d0. A write is skipped when T+0xa bit 1 is set (C).

| Slot | Writer (C) | Object | Gate |
|---|---|---|---|
| 4 `gsys_static_depth_shadow` | `pass_scene_pipeline` 0x806627ac; `pass_opaque_xlu` 0x80a47838 | `[R+0xba8]`+0x8e8; xlu R'+0x1568 | `[R+0xba8]`+0xc0d bit 7; xlu three float compares |
| 12 `gsys_gbuffer_material_id` | `view_system_slots_env_write` 0x80350470; `f_8360d180` | `[[[scene+0xbd0]+0x10]]`+0xf8 | none |
| 13 `gsys_gbuffer_shadow` | 0x803504ac; `pass_water_depth_copy` 0x80277744; `f_8360d180` | the water simulation ([water](water.md)) | its timer > 0 |
| 19 `gsys_depth_buffer` | `pass_opaque` 0x8066873c; `f_8067fe20` 0x8067ff20 | view entry +0x5128; list entry +0x2e0 | restored by `f_8028c510` 0x8028c63c and 0x80a480fc, so bound only in between |
| 23 `gsys_normal_modify` | `pass_scene_pipeline` 0x806630b0 | the inner mask's record ([light-probes](light-probes.md)) | T+0x2f0 = 0; `pass_vrs_bilateral` 0x8027469c restores |
| 24 `gsys_user0` | `pass_vegetation_compute` 0x80291700; env write 0x80350418 | sky LUT `[[scene+0xc98]+0x528]`+8 | `[[scene+0xc98]+0xbc0]` bit 2; the env write also 5 or 6 |
| 26 `gsys_user2` | 0x8035054c | the height map | — |
| 29 `gsys_user5` | `pass_scene_pipeline` 0x80662d2c | fog prepass record `[[R+0xb80]+0x10]` + 0xb90·view + 0x120 | `[R+0xb80]`+0x18 = 1, +0x38 bit 0 clear |

libs: `gsys::WriteViewSystemSlotsEnv`, `agl::SystemTextureTable::Write`. Draws read the slots through a snapshot:
`system_texture_table_write` 0x80667d20 (35 callers). So a draw gets the object of the last snapshot before its job. Run
request A22: log each snapshot's caller and slots 24 and 29.

`gsys_user2` (R16 array) binds swizzle (R, R, R, 1). `gsys_gbuffer_material_id` is 512×512×64 RGB10A2 in the game;
`gsys_static_depth_shadow` is a 4×4 placeholder in HF.

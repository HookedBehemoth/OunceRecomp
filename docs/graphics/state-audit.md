# The fixed-function state audit

The game's draw state in Hyrule Field was compared with that of the old renderer (hr, now deleted). This page keeps what differs, the answers we have and what
is open. Everything not listed was equal.

Evidence: `verify_hf_probe_P1` at present 1500 (2555 draws) and `verify_hf_state` (2645 draws, with depth bias, depth
clamp, alpha to coverage, topology, stencil, every target's blend and write mask). Scripts: `work/zoo/state_*.py`,
`sys_slots.py`, `swz_*.py`.

## Values the game uses (HF)

- Depth clears 1.0; mask clear (1, 1, 1, 1); water targets 5e4 and 0. The scene colour is not cleared (the sky covers
  it).
- Cull, front face 1, polygon fill, one sample, stencil off, divisors none, window origin upper left, near = −w.
  Viewport and scissor equal the target. No logic op, alpha test, depth bounds or conservative raster.
- Textures: formats are never reinterpreted, views cover whole images, 671 named textures keep their file swizzle.
- Samplers: anisotropy 2, LOD bias −0.5 (materials), compare LEQUAL only, no custom border. `gsys_projection0/1` use
  mipmap NEAREST (`STOPGAP(proj-sampler-filter)`).
- Blending: target 0 is SRC_ALPHA / 1−SRC_ALPHA unless the pass says otherwise; 300 draws have a different alpha
  equation (no effect: the scene colour has no alpha). Bloom upsample is ONE / CONSTANT_COLOR.
- Depth clamp: on in 512 draws (cascades, cube faces, two depth passes); off in the 2432² and 1024² shadow maps.
- Strips (277 draws, 116 with restart) and points (2 draws): hr draws the same triangles as lists.
- The scene colour and its half copy `gsys_color_buffer` are R11G11B10F; alpha reads 1. hr has the same since the audit.

## The depth bias (constant, clamp, slope)

| Pass | Draws | Bias |
|---|---|---|
| Cascade 0 | 51 | (6, 0, 7); see [shadows](shadows.md#the-depth-bias), `STOPGAP(cascade-bias)` |
| Cascades 1 and 2 | 325 | on, (0, 0, 0) |
| 2432² and 1024² maps | 19 of 20 | (0.2, 0, 7) |
| 1024² | 1 | (100000, 0, 5) |
| Main pass, fs 9c0cc728 (`Player_Child_Eyeshadow_01`) | 1 | (−5, 0, −0.5) |
| Depth-only 1920×1080 and 960×540, fs 8c76bc51, 3654588c | 11 | (−5, 0, −0.5) |

Parameters: `game::gfx::PolygonOffset` (reflected by `f_82d7c800`, `f_82d7c940`, `f_82d7dcb0`; type name 0x83d0717e). hr
sets the first row only. A water draw's −0.5 is its LOD bias. hr's static coarse map uses `STOPGAP(static-bias)`.

## Differences

- `gsys_gbuffer_after_fx`: some opaque materials are drawn blended with depth write (RE-1).
- Depth write for fs c06a1c7c (`Enemy_Tektite_Blue` eye outers): the game writes, hr does not (RE-1).
- Two mask draws of local shadows (fs da501c0f, c04435cb): `STOPGAP(shadow-prepass-host)` and [shadows](shadows.md). hr
  does not draw them (RE-2).
- `gsys_user2` (R16 array) binds swizzle (R, R, R, 1): check the captured view. Several system slots are neutral in hr
  (RE-4).

Fixes made: half copy and scene colour R11G11B10F; projection samplers; cascade 0 bias. The scene got 0.5 steps darker
per channel (this GPU rounds down when storing that format, inferred); `bloom_mask` beyond rounding 54 → 66 %.

## RE-1: opaque materials the game draws blended

| fs | Draws | Game | hr |
|---|---|---|---|
| d938c0e6665734cb | eye inners of `Npc_Hylia_MU_*`, `Npc_Zora_ZN_001` | SRC_ALPHA / 1−SRC_ALPHA, write, LEQUAL | opaque, EQUAL, no write |
| e0079929c149f5ea | `Land_HrlField_ReductionCliff_A_01`, `SoftEdge_RN1` (opaque, blend none, `gsys_gbuffer_after_fx` 1) | the same | the same |
| c14f609780b8eec2 | `Land_HrlField_CastleGate_A_01` `Mt_Land_Hrlcastle_BlackFade`, `..._HidingHoleJoint_A_04` `Mt_FadeBlack1` | the same | no blend, write |
| c06a1c7c902a60fe | `Enemy_Tektite_Blue` `Eye_Outer` / `Mt_Lens` | ONE / ONE, write, LEQUAL | ONE / ONE, no write |

The state is built per draw; see [gsys: the frame](../../libs/docs/gsys-frame.md) and `BindStateClassPlain`. The four
draws sit in job lists of their own (260998, 261004, 261006) with call chains 80089640 / 800790c8 → 80085ea4 → 8008154c,
apart from the main opaque list (I: a separate chunk or pass of the queue). Blend on is the job's default table on a
class with `c & 6`; ONE / ONE is a material table (mode 2 or 5). Depth write with blend needs the job's flag bit 2, or
mode 5 with `gsys_depth_test_write`.

Open (U): who writes the class byte, `MaterialSetEntry::stateClass` (made 0 by the constructor;
`model_shape_flags_from_material` 0x80518380 does not touch it; no store was found, I: a bulk copy). Who sets the job
flags. Run requests A22 and B4 ([run-requests](run-requests.md)).

## RE-2: the mask target's local depth shadows

Answered in [shadows](shadows.md#local-depth-shadows-the-lights-values-and-the-resolve-shader): the maps belong to the
lights of the local shadow manager. fs da501c0f draws the foliage shadow from the 2432² map, c04435cb the 1024² one:
write mask G | B, blend MIN, depth GEQUAL, cull front. The casters of the 2432² map include `Foliage_Turf_Alb` (fs
91d8621e, d7fb6538).

## RE-3: depth bias

Moved to the table above and [shadows, "The depth bias"](shadows.md#the-depth-bias).

## RE-4: the system slots hr binds as neutrals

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

libs: `gsys::WriteViewSystemSlotsEnv`. Draws read the slots through a snapshot: `system_texture_table_write` 0x80667d20
(35 callers). So a draw gets the object of the last snapshot before its job. Run request A22: log each snapshot's caller
and slots 24 and 29.

hr binds neutral: `gsys_depth_buffer` (10 draws), `gsys_normal_modify` (783), `gsys_gbuffer_material_id` (590; game
512×512×64 RGB10A2), `gsys_gbuffer_shadow` (8), `gsys_user0` (27 records, I: from snapshots before the sky),
`gsys_user5` (6), `gsys_static_depth_shadow` (a 4×4 placeholder in the game).

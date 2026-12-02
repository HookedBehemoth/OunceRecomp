# Frame passes the zoo does not reproduce

How a frame is built from models is in [gsys: the frame](../../libs/docs/gsys-frame.md). This page has the game's pass
structure, and the passes that are missing or partial in the zoo. The zoo's own order, with the game function of each
step, is in the header comment of `Renderer::render` (`hr/renderer.cpp`).

In short: a frame is recorded by worker threads into three lists. Each list is a series of passes. A pass draws one kind
of thing into one set of pictures.

Captures: `work/oot/runs/sample_kokiri_day`, `s28_dekutree`, `s30_kokiri_keys`, `s30_dekutree_keys` (each draw with its
pass key and call chain), `s32` (Kokiri, the fog targets).

Marks: C = traced in the code and seen in a capture; C-code = traced in the code only; I = inferred (by order, program
or target); U = not traced.

## Frame structure (C)

The main thread runs `frame_body` `f_8348c680` → `frame_proc_draw` 0x802eb020 → `frame_gate_primary` 0x802eb390 →
`frame_draw_tv` 0x8066fc80:

1. `frame_head_begin` 0x80665980.
2. `layer_lists_call` 0x807cd380: the CallCommands of the 9 agl::lyr layer lists. ModuleSystem worker jobs
   (`job_scheduler` 0x8007fe60) record them earlier through `layer_list_record_post` 0x8006cd60 and
   `layer_list_record_b` 0x8007ad40.
3. `pass_draw_main_screen` 0x802ab6c0 (UI, out of scope).
4. `pass_final_blit` 0x80285b00.

The presentation thread runs `frame_present_submit` 0x805902c0.

A layer's steps run through `layer_item_step` 0x8006e160 by step kind. The step order is the step index (C): its
recorders `layer_list_record_post` 0x8006cd60 (loop 0x8006d434..0x8006d598) and `layer_gpu_cull_graphics` 0x8007d2e0
(loop to 0x8007d4b4) call it for step 0, 1, 2, ... up to the count the layer's vfunc +0x20 returns, each step into its
own list `a2 + 1 + step` (`layer_list_record_b` 0x8006d404 / 0x8007d3fc). The captures show kinds 2, 4, 5, 7, 9
recording work.

| Step kind | Function | Hook raised (listener) |
|---|---|---|
| 0 | `layer_step_kind0` 0x8006fe10 | |
| 1 | `layer_step_kind1` 0x806dc280 (`ubo_view_camera_write`) | |
| 2 (worker list) | `layer_decals_static_shadow` 0x8006f9c0 | +0x50 (`f_802910a0`: GPU cull, vegetation compute) |
| 4 (main 3D list) | `pass_opaque_xlu` 0x80a47660 | +0x58 stage n (`f_806602e0` → `pass_scene_pipeline` 0x80660320) |
| 5 | `layer_scene_layers` 0x80070350 | +0x60 (`f_802771e0` "Ext::BeforeWater::FullDepthCopy") |
| 7 | `layer_post_effects` 0x8027e840 | +0x68 (`f_802740c0`: VRS, bilateral grid) |
| 9 | `layer_step_kind9` 0x802702e0 (AA) | |
| 3, 6, 8 | nothing | |

In `pass_opaque_xlu`, x21 is the pipeline and x19 the view (stride 0x5548). "Stage n" is `[x21+0x3b60]` vfunc +0x58 →
`pass_scene_pipeline`. Only stages 0, 8, 9, 0xc and 0x10 do anything (the switch on `[x1+0x18]`).

### Pass keys (C)

Each pass has a number. `pass_job_caller` 0x806688c0 and `render_pass_desc_init` 0x80554440 use it (w2, below 0x20,
per-view mask 0x1f6c27d00). Names: `gsys::RenderPipeline::InitPass`. The ones this page cites: 0 StaticDepthShadow, 1-4
cascades, 5 ZPrePass, 6 ZPrePass/Blend, 7-0xd the G-buffer passes and PreDeferredShading, 0xe DeferredShading, 0xf-0x12
reflection, 0x13 DepthSilhouette, 0x14 AfterDepthSilhouette, 0x15 Opa+AlphaMask (the opaque colour), 0x16 XluDepthFill,
0x17 XluSeal, 0x18 / 0x19 OpaWater / XluWater, 0x1a Xlu, 0x1b-0x1d Opa / Xlu / XluPtcl indirect, 0x1e / 0x1f reduced
buffer, 0x20 AfterToneMapping, 0x21 / 0x22 outline.

Draw counts per key in the s30 captures (Kokiri / Deku): 5 ZPrePass 535 / 219; 6 ZPrePass/Blend 12 / 24; 0x15 Opa 531 /
201; 0x14 12 / 24; 0x16 1 / 1; 0x17 10 / 1; 0x19 5 / none; 0x1a 48 / called with 0 draws; 0x1d 5 / 6. Key 0x13 is never
called.

## Missing and partial passes, in frame order


### Worker list (step kind 2)

| Id | Pass, recorder | Condition | Outputs, programs | Zoo (blank: missing) |
|---|---|---|---|---|
| W2 | GPU cull and foliage task lists: hook +0x50 → `f_802910a0` | foliage | args; `b6122162`, `44511d69`, `4247f1b4` | partial ([foliage](foliage.md)) |
| W3 | Occlusion depth and queries: `pass_occlusion_depth` 0x802ad740, `f_80684a40` |  | 256×144: 1 + 58 draws in Kokiri; read back by `f_80365f00` | hr runs libs `agl::DepthBufferEx` |
| W4 | Camera alpha: `pass_camera_alpha` 0x80291fc0 | draws: X+0x28 bit 1 and both lists non-empty | `6ccba775`; `02887b95`, `0777e778` ×78 (Deku) | hr runs libs `CameraAlphaRenderer`; item shapes 1, 2 not built (U) |
| W6 | Env cube faces: `pass_env_cube_capture_face` 0x80288e50 | writers of the face range (+0x1b8 / +0x1b9) not found | key jobs, sky, vfx | partial: the second key (M+0x148), the bake lights, listener phases 0 and 2, the face's clusters are missing |
| W7 | Probe cube copy, blended path: `pass_env_cubemap` 0x8025fee0 | object +0x40 bit 0 and `[+0x18] < 1`: `[+0x3a]` faces blended 0.2 | `1edafd48` | missing (the zoo does the first-fill, unblended copy) |

### Main 3D list (step kind 4, `pass_opaque_xlu`)

| Id | Pass, recorder | Condition | Outputs, programs | Zoo (blank: missing) |
|---|---|---|---|---|
| M1 | Scene depth helper: `pass_scene_depth_helper` 0x806790d0 (C-code) | `[view+0x54dc]` bit 0 and the +0x1b70 entry flag bit 4 clear |  |  |
| M2 | Stage 0: map hook: `map_frame_hook` 0x8048d2f0 (C-code) | always (HyruleField_Adult / KakarikoVillage branches) |  |  |
| M3 | Stage 0: depth probes: `pass_depth_probes` 0x802867f0 (`[x21+0xb60]`) → `pass_key_draw` |  | Kokiri: 4 × 480×270 key draws `365b92d2` |  |
| M5 | Water disturbance: `f_80278650` (`water_surface_vfx_draw`) | [water](water.md) |  | missing |
| M6 | Stage 0: `pass_sky_a` 0x802b8eb0 via `f_802b8d70` (C-code) |  | not the sky (no sky object, program or texture in it) | missing (purpose U) |
| M7b | Water surface sim: `pass_mip_chain_compute` from `water_surface_sim_gate` 0x8006718c | [water](water.md) | 32×32; `27e4d197`, `48590e0b`, `2872d992` (n = 6 in HF) | missing |
| M7d | GPU cull and probe interpolation: `cull_gpu_dispatch` 0x80364080 (`[x21+0xc80]`) |  | `4b03b304` 8×1×1 | missing (CPU bake) |
| M7e | Fluid simulation: `pass_fluid_sim` 0x802adf20 | the fluid object `[x21+0xb68]`: +0x30 == 1 and +8 bit 3 (cleared) | 7 dispatches; recipe in [fluid.md](fluid.md) |  |
| M9 | Reflection path: `pass_reflection` 0x8360b600, keys 5, 7-0xc, 0x10-0x12, `f_8360a1b0`, `f_836c3670` (C-code (off in every capture)) | `[x21+0x30f8] != 0` (branch at B28) | reflection colour, depth, blur; GBuffer |  |
| M10 | Compute 12×1; stage 1: `f_8067fe20` → `pass_compute_12x1` 0x8067ffb0 (I) |  | k3 `f78bce74` 18×1×1, `3237af3d` 20×1×1 |  |
| M11 | Light clusters: `pass_compute_242` 0x80664d00 → `view_frustum_cluster_dispatch` 0x80295f30 | `[x21+0x3b38]` = 2; else the worker list runs it (0 and 1) | 2 dispatches | ported; Kokiri p1100 equal |
| M14 | Soft-edge depth and ZPrePass/Blend: `pass_soft_edge_depth` 0x80666d20, key 6 (`pass_opaque`+0x140) | `[x0+8]+0x620` | SoftEdgeDepth; key 6 draws |  |
| M15 | Occlusion grid dispatch: `job_occlusion_grid_dispatch` | unless +0x1a8 bit 0 | (W3) |  |
| M19g | Occlusion grid gather: `pass_occlusion_grid_gather` | `[[x0+8]+0x10e8] == 1` (0x8067d82c) | read by the CPU cull `f_80365f00` only |  |
| M21 | Water-volume pass, remaining parts ([water.md](water.md)): `pass_closest_surface` 0x80299510 |  | Kokiri's primitive cubes (drawn from a storage buffer: `3953931c`, `d7203064`, `ca79a158`, `ae130d43`, `405c39c8`, `ce21e1ec`, `b4bd5e51`, `3c40ed9a`); no view test | partial |
| M23 | Volume mask: `pass_volume_mask` 0x83618e70 ("volume mask", "%d : depth/mask/raw") (C-code (off in s30)) | unless the `[x21+0x2ed8]` entry +1 bit 0 |  |  |
| M25 | AO bilateral: `pass_ao_bilateral` 0x80947090 ("ao_buffer", "bilateral(tmp)") (C-code (off in s30)) | the M23 entry flag set |  |  |
| M26 | `f_80656e30`; `f_836189c0` (U) | `[x21+0x168]+0x640` |  |  |
| M27b | Exposure sums, light visibility (#245): `exposure_pass_sum_c` (0x80661e74), `_b` (0x80661ef4), `_a` (0x80662098), `light_visibility_pass` 0x80658660 (0x80662124) |  | buffers C, B, A (0x1010 bytes: a 16-byte header of atomic sums, 256 16-byte records); the lights' counters; `aba5e6af`, `435a0138`, `59207944`, `6214a97b`, each 1×1×1 of 16×16 | missing: the zoo sets EV' = EV and the tint to 2^−EV ([palette-chain.md](palette-chain.md)) |
| M27c | Shadow prepass light buffer: `pass_shadow_prepass_light` 0x8065dca0 | `[x21+0xe37]` bit 3 | shadow_prepass_light_buffer (_temp, _half) |  |
| M27d | Local shadows: `f_80663ac0`, `pass_local_shadow` 0x80255be0 | `[ba8]+0xc0d` bit 7 for the last | 256² atlas; Kokiri: 18 + 1 draws, 1024² and 1920×1080 | partial ([shadows](shadows.md)) |
| M27e | Depth reprojection: `pass_depth_buffer` 0x8065c660 (C-code) |  |  |  |
| M27f | Wet mask: `pass_wet_mask` (C-code) | `[x21+0xb80]+0x18 == 1` and +0x38 bit 0 clear |  |  |
| M27h | Deferred lighting: `pass_deferred_lighting` 0x8066bec0 (`[x21+0xc30]`) | `[x27+0xd08]+0x248`, 0x80662a90..0x80662b00 | `1a291c2d`, `baa8a431`, `f049ae0c` | missing: the zoo lights in the colour pass (I) |
| M27i | Water depth draws `pass_fog_prepass_depth` 0x8028a7f0, skin shading `pass_skin_shading` 0x8028ca00, half depth `pass_fog_half_depth` 0x80289590 | fog object gates; skin: `[x21+0xc20]` | Kokiri: 4 × `82d6442d` (Model program 1541), 1 × `6393d9f1`; skin programs `1a291c2d`, `baa8a431`, `493d45d6`, `f049ae0c`, `e2289778`, blurs `8a5ced89`, `6bb1b84c`, `fd111287` | partial: the draws are missing |
| M27j | Fluid depth `pass_fluid_depth` 0x802ad020, fluid fog `pass_fluid_fog` 0x80295650 (in `pass_fog_water` 0x8028b110); `pass_reduce_prepass` 0x8027a310; shading-rate image | ReducePrePass: fog gates, `[[g_84ca2bc8]+0x13ee]` bit 6, `vfx_group_has_emitters` 0x8027be40 (0x400000) | `0e5d6287`, `128f711b`; 960×540 RGBA16F cleared (0, 0, 0, 1) then vfx (DrawPass 22) | partial ([fluid](fluid.md), [vfx-sim](vfx-sim.md)) |
| M27k | Env UBOs: `f_802b9490` (`[x21+0xe48]`): `ubo_env_block_write` ×5 (C-code) |  |  | partial (the zoo writes the env block from the palette) |
| M28 | Stage 0xd, DeferredShading: `f_8360daf0` → key 0xe, `f_8360dbe0` (C-code (U whether on)) | `f_8360daf0` returns true |  |  |
| M30 | Depth silhouette: keys 0x13, 0x14 (`pass_opaque_xlu`+0xa44; via `f_8360dcd0`: 0x21, 0x22) (C (0x14), C-code (0x13)) |  | key 0x14 draws |  |
| M34 | XluDepthFill, XluSeal: key 0x16 (`pass_opaque_xlu`+0xac0, after 0x13 / 0x14, before M33); systex 0x12, key 0x17 (+0xb5c, after M33) |  |  |  |
| M37a | Shading-rate palette: `[x21+0xc10]` (C-code) |  |  | missing (VRS, optional) |
| M37b | Stars: `pass_stars` 0x80663980 (`[x21+0xc38]`) (C-code (off in every capture)) | `[stars+0x700] == 1` | `11663c87` |  |
| M37c | Sun occlusion: `pass_scene_dispatch` 0x8065fa70 (`[x21+0xb50]`; bindings 0x80b693b0) | `[x21+0xb50]` ≠ 0 | `600f56f6` 1×1×1: atomic min of 1000 × cReducedBuffer.a over 8×8 texels at the sun's screen point (cParameters.xy). cReducedBuffer = fog view +0x28 with the fog gates, else view +0x4958 or a default. cParameters = item +0x90 (s30: 1.26, 2.62, 1, 1), writer U | missing; only the CPU reads it (reader U) |
| M37e | `f_802ab030` (`[x21+0xbd8]`, stage 0x10 0x806606c0) |  | Kokiri (s30 p1500): 1 quad draw (`agl_quad_texture_draw`) and 58 query draws (`f_80684b20`) 480×270 |  |
| M37f | Indirect Opa/Xlu after Opa: systex 0x1d, `pass_key_draw` ×2 ("Model(IndirectOpaAfterOpa)") (C-code) | `[view+0x600]` |  |  |

### Scene layers (step kind 5, `layer_scene_layers`; gate `[view+0x54dc]` bit 0)

| Id | Pass, recorder | Condition | Outputs, programs | Zoo (blank: missing) |
|---|---|---|---|---|
| L1 | Half colour: `pass_half_color` | +6 bit 0, view +0xa bit 1 | 960 colour, rt51 `ba5be890` | partial: STOPGAP(half-copy), placed before the first translucent |
| L2 | Hook 0 (FullDepthCopy), water: `pass_scene_layers_b` 0x80668370: keys 0x18 OpaWater, 0x19 XluWater; hook 1 | +6 bit 0 | key 0x19 at `pass_scene_layers_b`+0x84 | partial: the zoo draws water with the opaque, after the half copy |
| L3 | Translucent: systex 0x14, 0x18, key 0x1a (`layer_scene_layers`+0x1bc) | `[view+0x4d48]` bit 0 |  | partial: STOPGAP(xlu-order), back to front |
| L4 | Hook 2; second half colour: `pass_half_color` (C-code) | +5 bit 7 |  |  |
| L5 | OpaIndirect, XluIndirect, XluIndirectPtcl: systex 0x15, keys 0x1b, 0x1c, 0x1d (`layer_scene_layers`+0x338) (C (0x1d)) | any of `[view+0x4e18 / 0x4ee8 / 0x4fb8]` bit 0 | key 0x1d draws |  |
| L6 | ReducedBuffer/Xlu: `f_8027f2b0`: systex 0x16, key 0x1e ("RenderBuffer::color(ReducedBuffer)"); `f_8360def0`: systex 0x17, key 0x1f (C-code) |  | 480×270 |  |
| L7 | Shadow mask temp: `pass_shadow_mask_temp_draw` 0x83626e70 (C-code) | `[x20+0xd00]`, `[+0xae8]+0x840 == 1`, +0x5d0 bit 0 |  |  |

### Post effects (step kind 7, `layer_post_effects`; gate +0x54dc bit 0) and AA (step kind 9)

| Id | Pass, recorder | Condition | Outputs, programs | Zoo (blank: missing) |
|---|---|---|---|---|
| P1 | Hook 0; `f_8027f4c0`; hook 2 (U) |  |  |  |
| P2 | Radial blur: `f_8361b770`, `f_8361aee0` / `pass_radial_blur` 0x8361b1a0 ("radial_blur_HalfBuffer"), `f_8361b890` (`[x22+0x1af8]`) (C-code) | `[x22+0x1aa0]+0x860 == 1` |  |  |
| P5 | Fog TYPE 3: `pass_fog_type3` 0x802a54e0 (< `pass_vrs_bilateral`+0x404) | the fog gates and fog view +0x10 (ReducePrePass's target) set; `pass_vrs_bilateral` frees it each frame (0x802747e0..0x8027481c) | full-screen draw into the HDR colour, blend on; reads the full NLD, the half NLD and ReducePrePass's 960×540 RGBA16F; rt57 `1371acdc` (VS `a91f8e8c`, FS `0996f709`) | missing: runs only when ReducePrePass ran (M27j) |
| P9 | Motion blur: `f_83579320`, `pass_motion_blur` 0x8357aa80 (C-code) | `[x22+0x19f0]+0x920 == 1` | aglMotionBlur::tmp_tex |  |
| P11 | Hook 3; depth grid compute: `f_8067e030` (from `pass_vrs_bilateral`) (C-code) |  |  |  |
| P12 | XLU z-prepass: systex 0x1b, `pass_xlu_zprepass` 0x80680b80 (C-code) | +0x504 == 1 |  |  |
| P14 | Tail calls: `f_835a5a20`, `f_8360c0a0`, `f_834c2000`, `f_8360de60` (half colour) (U) | `[x22+0x2f08]+0x5e0`, +0x560 and 0x54d9 bit 6, `[x22+0x1aa0]+0x7a0` |  |  |
| A2 | AfterToneMapping: key 0x20 (`layer_step_kind9`) (C-code) |  |  |  |
| A3 | `f_8027aa60` ("copy"), `f_80270700` list end (U) |  |  |  |

The zoo draws vfx methods 5 and 3 into the fog pre-pass pair (single-particle emitters only; [vfx.md](vfx.md)). Not in
the zoo: the vfx compute (`gsys_vfx_compute` 0x80664210, M7a / M7f / M38), vfx draw methods 7 and 9 (P3, P6) and the
other particle passes, the snapshot (M4), the debug passes (M35, P7) and the UI.

### CPU work feeding the GPU

| Work | Function | Mark | Zoo |
|---|---|---|---|
| Occlusion grid read and CPU occlusion cull | `f_80365f00` → `f_80822260` / `f_808226e0` | C | libs `GridOccluder`; the zoo draws everything |
| Light lists | `view_frustum_cluster_dispatch` 0x80295f30 ([agl](../../libs/docs/agl.md#light-grid)); the header is 1×1×1 in every sample | C; U: the light records' writers | ported; inputs captured |
| Exposure | `exposure_light_readback` 0x80357060 (moving averages), `scene_env_value_adjusted` 0x803d94b0 (EV'), `scene_env_wm_apply` 0x803dab48 | C | partial: EV' = EV, tint 2^−EV |
| Dynamic resolution | `f_8007c120` (timestamps `f_80354060`) | C | missing (not needed: fixed 1920×1080) |

## Open questions

- The layer step order, and which agl::lyr layer is which (data at init).
- The tonemap's recorder inside `layer_post_effects`.
- `f_80278650`, `f_80656e30`, `f_836189c0`, `f_8028c510`, `f_8067acb0`, `f_8027f950`, `f_80273120`, `f_8027aa60`.
- Unmapped capture groups: the worker list's 80×45 pair condition; main list rt24-26 (960×540), rt31-33 (480×270), rt55
  `65ecafe5`.
- The SSAO Detect block's packing function (`ssao_compute_detect` u0; the values are `gsys/ModelSceneShadowParam` `SSAO`
  fields, [shadows.md](shadows.md) "Open questions").
- The condition of the closest-surface pass (M21: Kokiri and HF only).
- The palette names of colour 0x52 and of `f_803e57d0` index 0x23. (The exposure param struct and exposure +0x310 are in
  [palette-chain.md](palette-chain.md).)
- The CPU reader of the sun occlusion word; the writer of its cParameters (+0x90 UBO).
- The program the water materials take for the FogPrePass::OpaWaterDepth / XluWaterDepth keys; `pass_skin_shading`'s
  inputs.
- The writer of AglDepthBufferExView +0x300 (32, 18) ([post-chain.md](post-chain.md) "Depth analysis").
- The colour pass's depth clear: the zoo re-clears depth for the colour pass, while the game draws EQUAL with no depth
  write after the prepass. Read `pass_scene_pipeline`'s M31 target begin for its clear flags.

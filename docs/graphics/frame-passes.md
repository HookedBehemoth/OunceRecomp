# Frame passes: the game's pass structure

How a frame is built from models is in [gsys: the frame](../../libs/docs/gsys-frame.md); which engine code libs
translated is in [frame-spine](seam/frame-spine.md). Every pass of the frame below is libs code now (`gsys_Layer3D.h`,
`gsys_Layer3DOpaqueXlu.cpp`, the game's calls in `gsys_GameLayer3D.h` and the classes named per row). This page keeps the game's pass
structure, the rows other files cite, and open questions.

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

## Passes cited elsewhere

Other files cite these ids (labels.txt, [water](water.md)).

### Worker list (step kind 2)

| Id | Pass, recorder | Condition | Outputs, programs | libs |
|---|---|---|---|---|
| W6 | Env cube faces: `pass_env_cube_capture_face` 0x80288e50 | writers of the face range (+0x1b8 / +0x1b9) not found | key jobs, sky, vfx | `gsys_EnvCubeCapture.h` |
| W7 | Probe cube copy, blended path: `pass_env_cubemap` 0x8025fee0 | object +0x40 bit 0 and `[+0x18] < 1`: `[+0x3a]` faces blended 0.2 | `1edafd48` | `agl::env::CubeProbeCopy` |

### Main 3D list (step kind 4, `pass_opaque_xlu`)

| Id | Pass, recorder | Condition | Outputs, programs | libs |
|---|---|---|---|---|
| M2 | Stage 0: map hook: `map_frame_hook` 0x8048d2f0 (C-code) | always (HyruleField_Adult / KakarikoVillage branches) |  | `gsys_MapFrame.h` |
| M7e | Fluid simulation: `pass_fluid_sim` 0x802adf20 | the fluid object `[x21+0xb68]`: +0x30 == 1 and +8 bit 3 (cleared) | 7 dispatches ([fluid.md](fluid.md)) | `gsys_FluidSim.h` |
| M9 | Reflection path: `pass_reflection` 0x8360b600, keys 5, 7-0xc, 0x10-0x12, `f_8360a1b0`, `f_836c3670` (C-code (off in every capture)) | `[x21+0x30f8] != 0` (branch at B28) | reflection colour, depth, blur; GBuffer | `gsys_Reflection.h` |
| M23 | Volume mask: `pass_volume_mask` 0x83618e70 ("volume mask", "%d : depth/mask/raw") (C-code (off in s30)) | unless the `[x21+0x2ed8]` entry +1 bit 0 |  | `gsys_VolumeMask.h` |
| M25 | AO bilateral: `pass_ao_bilateral` 0x80947090 ("ao_buffer", "bilateral(tmp)") (C-code (off in s30)) | the M23 entry flag set |  | `gsys_ScreenSpaceOcclusion.h` |
| M27c | Shadow prepass light buffer: `pass_shadow_prepass_light` 0x8065dca0 | `[x21+0xe37]` bit 3 | shadow_prepass_light_buffer (_temp, _half) | `gsys_ShadowPrepass.h` |
| M27i | Water depth draws `pass_fog_prepass_depth` 0x8028a7f0, skin shading `pass_skin_shading` 0x8028ca00, half depth `pass_fog_half_depth` 0x80289590 | fog object gates; skin: `[x21+0xc20]` | Kokiri: 4 × `82d6442d` (Model program 1541), 1 × `6393d9f1`; skin programs `1a291c2d`, `baa8a431`, `493d45d6`, `f049ae0c`, `e2289778`, blurs `8a5ced89`, `6bb1b84c`, `fd111287` | `gsys_SceneDispatch.h`, `gsys_SkinShading.h` |
| M27j | Fluid depth `pass_fluid_depth` 0x802ad020, fluid fog `pass_fluid_fog` 0x80295650 (in `pass_fog_water` 0x8028b110); `pass_reduce_prepass` 0x8027a310; shading-rate image | ReducePrePass: fog gates, `[[g_84ca2bc8]+0x13ee]` bit 6, `vfx_group_has_emitters` 0x8027be40 (0x400000) | `0e5d6287`, `128f711b`; 960×540 RGBA16F cleared (0, 0, 0, 1) then vfx (DrawPass 22) | `gsys_FluidFog.h`, `gsys_SceneDispatch.h` |
| M28 | Stage 0xd, DeferredShading: `f_8360daf0` → key 0xe, `f_8360dbe0` (C-code (U whether on)) | `f_8360daf0` returns true |  | `gsys_Layer3DOpaqueXlu.cpp` |
| M30 | Depth silhouette: keys 0x13, 0x14 (`pass_opaque_xlu`+0xa44; via `f_8360dcd0`: 0x21, 0x22) (C (0x14), C-code (0x13)) |  | key 0x14 draws | `gsys_Layer3DOpaqueXlu.cpp` |
| M37b | Stars: `pass_stars` 0x80663980 (`[x21+0xc38]`) (C-code (off in every capture)) | `[stars+0x700] == 1` | `11663c87` | `gsys_Stars.h` |
| M37c | Sun occlusion: `pass_scene_dispatch` 0x8065fa70 (`[x21+0xb50]`; bindings 0x80b693b0) | `[x21+0xb50]` ≠ 0 | `600f56f6` 1×1×1: atomic min of 1000 × cReducedBuffer.a over 8×8 texels at the sun's screen point (cParameters.xy). cReducedBuffer = fog view +0x28 with the fog gates, else view +0x4958 or a default. cParameters = item +0x90 (s30: 1.26, 2.62, 1, 1), writer U | `gsys_SceneDispatch.h`, `SunOcclusion` |

### Scene layers (step kind 5, `layer_scene_layers`; gate `[view+0x54dc]` bit 0)

| Id | Pass, recorder | Condition | Outputs, programs | libs |
|---|---|---|---|---|
| L7 | Shadow mask temp: `pass_shadow_mask_temp_draw` 0x83626e70 (C-code) | `[x20+0xd00]`, `[+0xae8]+0x840 == 1`, +0x5d0 bit 0 |  | `gsys_SunShadow.h` |

### Post effects (step kind 7, `layer_post_effects`; gate +0x54dc bit 0)

| Id | Pass, recorder | Condition | Outputs, programs | libs |
|---|---|---|---|---|
| P2 | Radial blur: `f_8361b770`, `f_8361aee0` / `pass_radial_blur` 0x8361b1a0 ("radial_blur_HalfBuffer"), `f_8361b890` (`[x22+0x1af8]`) (C-code) | `[x22+0x1aa0]+0x860 == 1` |  | `gsys_RadialBlur.h` |
| P5 | Fog TYPE 3: `pass_fog_type3` 0x802a54e0 (< `pass_vrs_bilateral`+0x404) | the fog gates and fog view +0x10 (ReducePrePass's target) set; `pass_vrs_bilateral` frees it each frame (0x802747e0..0x8027481c) | full-screen draw into the HDR colour, blend on; reads the full NLD, the half NLD and ReducePrePass's 960×540 RGBA16F; rt57 `1371acdc` (VS `a91f8e8c`, FS `0996f709`) | `gsys_SceneDispatch.h` |
| P9 | Motion blur: `f_83579320`, `pass_motion_blur` 0x8357aa80 (C-code) | `[x22+0x19f0]+0x920 == 1` | aglMotionBlur::tmp_tex | `gsys_MotionBlur.h` |
| P12 | XLU z-prepass: systex 0x1b, `pass_xlu_zprepass` 0x80680b80 (C-code) | +0x504 == 1 |  | `gsys_XluZPrePass.h` |

## Open questions

- Which agl::lyr layer is which (data at init).
- The SSAO Detect block's packing function (`ssao_compute_detect` u0; the values are `gsys/ModelSceneShadowParam` `SSAO`
  fields, [shadows.md](shadows.md) "Open questions").
- The condition of the closest-surface pass (`pass_closest_surface`: Kokiri and HF only).
- The palette names of colour 0x52 and of `f_803e57d0` index 0x23. (The exposure param struct and exposure +0x310 are in
  [palette-chain.md](palette-chain.md).)
- The CPU reader of the sun occlusion word (M37c).
- The program the water materials take for the FogPrePass::OpaWaterDepth / XluWaterDepth keys; `pass_skin_shading`'s
  inputs.
- The writer of AglDepthBufferExView +0x300 (32, 18) ([post-chain.md](post-chain.md) "Depth analysis").

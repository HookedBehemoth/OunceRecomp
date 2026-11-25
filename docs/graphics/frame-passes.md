# The game's frame, pass by pass, and the zoo against it (2026-11-25)

The ordered inventory of what the game records in a frame, each entry cited to the function that records it or
decides it, checked against two drawlog captures (`work/oot/runs/sample_kokiri_day`, `work/oot/runs/s28_dekutree`; since slice 30
also `work/oot/runs/s30_kokiri_keys` and `s30_dekutree_keys`, whose drawlog carries the pass key and the guest call
chain of every draw, section 2;
`work/oot/runs/manifest/pstats.csv` for the cascade and cube sizes) and diffed against the zoo
(`zoo/render/renderer.cpp` `Renderer::render` / `present`, `zoo/main.cpp`). It replaces the INFERRED pass rows of
[pass-manifest.md](pass-manifest.md) and `work/assets/native/engine-frame.md` where they disagree.

Marks:
- **C**: traced in the code (the recording function and the branch that decides it) and seen in a capture.
- **C-code**: traced in the code; not in either capture (the condition that was off is given).
- **I**: inferred: the capture shows the group but the recording call is matched only by order, program or target.
- **U**: untraced.

Zoo column:
- **in**: same place in the order, same conditions.
- **partial**: present but stubbed, zeros, a captured block, a stand-in, or out of order.
- **missing**: not in the zoo.
- **out**: out of the zoo's scope (UI, vfx particles, debug).

## 0. How the frame is built (C)

- Main thread: `frame_body f_8348c680` → `frame_proc_draw 802eb020` → `frame_gate_primary 802eb390` →
  `frame_draw_tv 8066fc80`:
  1. `frame_head_begin 80665980`
  2. `layer_lists_call 807cd380`: CallCommands of the 9 agl::lyr layer lists, recorded earlier by the ModuleSystem
     worker jobs (`job_scheduler 8007fe60`) through `layer_list_record_post 8006cd60` / `layer_list_record_b 8007ad40`
     (list begin `0x8007b0c8`).
  3. `pass_draw_main_screen 802ab6c0` (UI, **out**)
  4. `pass_final_blit 80285b00` (the window copy; the k4 gate list `lr 0x802eb3fc`, one 1920x1080 sRGB draw)
- Presentation thread: `frame_present_submit 805902c0` (QueueSubmit and fence).
- A layer's steps run through `layer_item_step 8006e160` by step kind. The order of the steps is data set at init (**U**
  in code; the capture order is kind 2 (worker list), then kinds 4, 5, 7, 9 in the main 3D list).

| step kind | function | hook raised (listener) |
|---|---|---|
| 0 | `layer_step_kind0 8006fe10` | |
| 1 | `layer_step_kind1 806dc280` (`ubo_view_camera_write`) | |
| 2 | `layer_decals_static_shadow 8006f9c0` | +0x50 (`f_802910a0`: GPU cull, vegetation compute) |
| 4 | `pass_opaque_xlu 80a47660` (the 3D pipeline) | +0x58 stage n (`f_806602e0` → `pass_scene_pipeline 80660320`) |
| 5 | `layer_scene_layers 80070350` | +0x60 (`f_802771e0` "Ext::BeforeWater::FullDepthCopy") |
| 7 | `layer_post_effects 8027e840` | +0x68 (`f_802740c0`: VRS, bilateral grid) |
| 9 | `layer_step_kind9 802702e0` (AA) | |
| 3, 6, 8 | nothing | |

### 0.1 Pass keys are the Model(...) pass index (C)

`pass_job_caller 806688c0 (pipeline, ctx, w2)` and the pass descriptor builder `render_pass_desc_init 80554440 (pipeline,
view, w2)` share one index space: both bound w2 by `cmp w2, #0x20` and test the same per-view mask `0x1f6c27d00`, and
`80554440`'s jump table (0x8055458c) names each index. So every `pass_job_caller` call site names its pass:

| key | pass | key | pass |
|---|---|---|---|
| 0 | StaticDepthShadow/ZOnly (`f_80555e40`) | 0x13 | DepthSilhouette/ZOnly |
| 1-4 | DepthShadow/ZOnly, cascade w2-1 (`f_80555a90`) | 0x14 | AfterDepthSilhouette/Opa+AlphaMask |
| 5 | ZPrePass (`f_80555c30`) | 0x15 | Opa+AlphaMask (the opaque colour) |
| 6 | ZPrePass/Blend | 0x16 | XluDepthFill |
| 7-0xa | `f_8360e5f0` / `e740` / `e870` / `e9a0` (U: reflection helpers) | 0x17 | XluSeal |
| 0xb | PreDeferredShading | 0x18 | OpaWater |
| 0xc | PreDeferredShading(Xlu) | 0x19 | XluWater |
| 0xd | GBuffer/Xlu | 0x1a | Xlu |
| 0xe | DeferredShading | 0x1b | OpaIndirect |
| 0xf | `f_834a7d10` (U) | 0x1c | XluIndirect |
| 0x10 | Reflection/XluZPrePass/Opa+AlphaMask | 0x1d | XluIndirectPtcl |
| 0x11 | Reflection/Xlu | 0x1e | ReducedBuffer/Xlu |
| 0x12 | Reflection/XluZPrePass/Xlu | 0x1f | ReducedBufferQuat/Xlu |
| | | 0x20 | AfterToneMapping |
| | | 0x21, 0x22 | `f_8360e4d0` (U) |

Check: the depth prepass `pass_opaque 806685b0` calls key 5 (ZPrePass) and, after `pass_soft_edge_depth`, key 6
(ZPrePass/Blend); the colour pass in `pass_opaque_xlu` is key 0x15 after systex 0xf; `pass_scene_layers_b` calls 0x18 /
0x19 (water); `layer_scene_layers` 0x1a-0x1d; `f_8027f2b0` 0x1e with "RenderBuffer::color(ReducedBuffer)";
`layer_step_kind9` 0x20; `f_8006fbc0` (static shadow) key 0. The s28 capture's 241 prepass draws (LESS, dw1) and 218
colour draws (EQUAL) are keys 5 and 0x15.

## 1. The frame in order

The 3D list order (`pass_opaque_xlu` main path, `x21` the pipeline, `x19` the view, stride 0x5548). "stage n" is
`hook(n)`: `[x21+0x3b60]` vfunc +0x58 → `pass_scene_pipeline`; only stages 0, 8, 9, 0xc and 0x10 do anything there
(the switch on `[x1+0x18]`: B61, tail `f_80660190`, B123, B154, B4).

| # | pass | recorded by (address) | condition | in / out | programs (capture) | when | mark | zoo |
|---|---|---|---|---|---|---|---|---|
| **W** | **worker layer list (step kind 2)** | | | | | | | |
| W1 | static sun shadow depth (fine, coarse) | `f_8006fbc0` → `pass_static_shadow_depth`, key 0 | the static shadow changed | StaticDepthShadow maps | kokiri k3 1024x1024 x18 | on demand | C | in (own submission when it changes) |
| W2 | GPU cull + foliage task lists | hook +0x50 → `f_802910a0` (async list #241) | foliage present | indirect args | k5 `b6122162`, `44511d69`, `4247f1b4` | every frame | C | partial (zoo: draw list, Moss task, then vegetation_mesh_placement's groups from one table: Turf STEP 0 / 1, Undergrowth4 leaf STEP 0 / 1 type 0 (slices 40, 41); the draws in the prepass, the cascades (per drawer, foliage.md 8) and the colour pass (slice 42); Stone task + mesh with a task step per cascade, params from ResStoneList (slice 43); LowTree / Ornament unit blocks built from their files with the traced param ids and run through the draw list (slice 44); their impostor dispatches (cull_dispatch_lists, colour and cascades), leaf groups STEP 0 type 3 / STEP 1 types 2, 3 and the three impostor draws (slice 45, foliage.md 7, 8, 10.8); UboCtx / ShootLeaf / ShootBranch / moss params / node pool / leaf and flower blocks still captured) |
| W3 | occlusion depth 256x144 + occlusion queries | `job_occlusion_grid_dispatch` (from `pass_opaque`, unless `+0x1a8` bit 0) | | occlusion grid, read back by `f_80365f00` | `d31709d4`, `950563ab` x11, DISP `6ccba775` | every frame | I (list placement) | missing |
| W4 | 80x45 pair | `f_80292ef0` / `f_8043f6a0` via `f_80291fc0` (s30 call chains) | U | | `02887b95`, `0777e778` x78 (dekutree only) | | C (recorder); condition U | missing |
| W5 | sky in-scatter LUT bake (x2), sky analyze | `pass_vegetation_compute` (hook +0x50) +0x61c / +0x63c → `sky_bake_on_demand_gate 80291850`, `pass_sky_lut 802a1ab0` for the sky objects `[scene+0xc98]` and `[scene+0xca0]`; then `exposure_record_pass 80291ab0` (+0x6c4) (sky.md "The chain" rows 4, 5) | `[c98]+0xbc0` bit 2 and w25 bit 3 clear; `pass_sky_lut`: bc0 bits 0-2 set, bit 16 clear, bit 5 or 6, the view set's byte +0 == 1 | the skybin 3D LUT (sky+0x330), the dims block (sky+0xb18), the atmosphere block (set+0x480, `sky_atmosphere_block_write 8049a0c0`) → each set's 256x256 RGBA16F; `sky_analyze` adds the sky SH into gsys_user1 +0x30..+0x6c | `37178ba0` x2 (bt `802a1e58` < `802916c0` / `802916e0`), `499dbfd0` (bt `80291768`) (`138596a0` / `7984161d` are `pass_compute_242`'s, section 4) | every frame | C | in (slice 35: the main sky's bake and `sky_analyze` on the GPU; the LUT is bit-exact against Kokiri #459 and Sage #458; the cube sky `[ca0]` is not made) |
| W6 | env cube capture, one face | `pass_env_cube_capture_gate 80288be0` (`layer_decals_static_shadow+0xe4`) → `pass_env_cube_capture 80288d10` → `pass_env_cube_capture_face 80288e50` (ambient-probe.md 2.0 step 1): face camera `pass_env_cube_camera 8025e740` (the six LookAt bases of `pass_env_cube_face_table`), depth clear, the cube key job (mgr+0x48: `gsys_cube_map` / `_only` materials with their cubemap programs, terrain cube programs), listener phase 1 (the cube sky `[ca0]` via `f_80279e10` → `sky_draw`, depth test on; vfx), phase 2 (bake lights) | view +0x54dc bit 2, `[scene+0x30f0]` set, `[[x0+8]+0x540] == 1`; faces `[entry+0x1b8]` .. `[+0x1b9]` (writer U) | raw 128² R11G11B10F cube layer = face, D32F 128² | kokiri k2 128x128 x135, dekutree x115 (s30 bt `80288df8`); colour not cleared (s32) | one face a frame | C | done, slice 37; slice 38: the per-camera list cull (`cull_cpu_shapes` 0x8009fb3c, cameras from `env_cube_frame_setup` f_8035d6a0, near 0.1 / far 45 or 100 by `env_cube_cull_far_set` f_80ea2d60; the instance sphere I), the last LOD, the cube sky's near / far from the cull camera and its EQUAL compare (ambient-probe.md 2.0 "The cube cull"). Not done: the terrain's own cull, the bake lights (phase 2 traced in slice 39: `bake_light_cube_draw 8098bff0` over the Bake/Light bklight points, lights.md 4), the vfx |
| W7 | raw cube mips; copy into the probe cube | mips: `pass_env_cube_face_end 802b7f70` → `pass_cubemap_filter_caller 8086e790` → `pass_cubemap_filter 807d3000` (agl_common `cubemap_mipmap`, table index 183; ambient-probe.md 2.0 step 2); copy: `pass_env_cubemap 8025fee0` (`pass_vegetation_compute+0x138`; agl_common `texture_cube_map` `1edafd48`, step 3) | mips: after the sixth face; copy: object +0x40 bit 0, `[+0x18] >= 1` → all 6 faces unblended, else `[+0x3a]` faces blended 0.2 | raw cube mips 1-7; probe cube `gsys_cube_map` all mips | copy: `1edafd48` 2 faces x 128 → 1, bc a 0.2 (s30 bt `802911dc`); `cubemap_mipmap` in no capture (it runs on a sixth-face frame only) | every frame (copy); every 6th (mips) | C (I: the filter object is the entry's +0x1b0) | done, slice 37 (the first-fill copy only) |
| W8 | noise generators (the volume fog noise #582 / id850 = generator 2) | `pass_vegetation_compute` 0x8029172c → `noise_gen_holder_render 80291c60` (holder `[scene+0xbd0]`) → vtable +0x70 (`noise_gradient_render 80653910`, `noise_render_common 80653a60`) | `[x21+0x54dc]` bit 2 (in pass_vegetation_compute); per generator its dirty word +0x218 != 0 (set by the ctor and the parameter setters only) | 64 slices into R8_UNORM 64³ (generator 2) | agl `noise_gradient` variation 4: VS `4bb0450e0636233b`, FS `03342c9e55ab5a69` (fog.md 7c) | once, on the first frame after load | C | missing |
| **M** | **main 3D list, step kind 4: `pass_opaque_xlu`** | | | | | | | |
| M1 | scene depth helper | `pass_scene_depth_helper 806790d0` | `[view+0x54dc]` bit 0 and the `+0x1b70` entry flag bit 4 clear | | | | C-code | missing |
| M2 | stage 0: map hook | `f_8048d2f0` | always (HyruleField_Adult / KakarikoVillage branches) | | | every frame | C-code | missing (S) |
| M3 | stage 0: depth probes | `pass_depth_probes 802867f0` (`[x21+0xb60]`) → `pass_key_draw` | | probe depth | kokiri 4 x 480x270 key draws (`365b92d2`: section 2's "8 k2 480x270 depth draws") | every frame | C | missing |
| M4 | stage 0: snapshot | `pass_snapshot`, `f_836ccdf0` (`pass_snapshot_models`) | `54dc` bit 2, `[x21+0x3b68]`, `[x21+0x168]+0x4c0 == 1` | SnapshotColor/Depth | | on demand (photo) | C-code | out |
| M5 | stage 0: "countup" pass | `f_80278650` (`[x21+0xc58]`) | | | | every frame | U (purpose) | missing |
| M6 | stage 0: `f_802b8d70` → `pass_sky_a 802b8eb0` (not sky: slice 33 found no sky object, program or texture in it; purpose U) | `f_802b8d70` | | | rt1 `156c6f1c` x3 is `f_8027b1b0` (vfx), not this (s30) | | C-code | missing (purpose U) |
| M7 | stage 0: compute list #239 | `frame_compute_list_begin`, waits bd8 / c20 / c68 | | | | every frame | C | |
| M7a | — vfx compute (2) | `gsys_vfx_compute 80664210` | `54de & 3 == 3` and `54dc` bit 2 | | | | C-code | out |
| M7b | — the water surface sim (water.md 6b/6c; not a mip chain despite the label) | `pass_mip_chain_compute` (tail call from the gate `water_surface_sim_gate` 0x8006718c: after a disturbance (bits 0x1c0) and while the 3 s timer is ≥ 0; `pass_scene_pipeline` calls the gate at +0xccc and +0x3040) | | 32x32 | reset entry (bit 0), `27e4d197` (TYPE 2), `48590e0b` (TYPE 1) x(n−1), `2872d992` (TYPE 5 → id872); n = 6 in HF | while the timer runs | C | missing |
| M7c | — env cube analyze | `pass_env_cube_compute 80295060` (slice 36: WaitEvent `[x22+0x1334]`, `ubo_env_block_write` when `[[x22+0xbf0]+0x40]`, then `env_cube_exposure_pass 802952b0` with `[x22+0xc00]`; no other dispatch: the 8x1x1 `4b03b304` is `cull_gpu_dispatch`'s, M7d, s30 bt `8036460c` < `8066104c`) | | gsys_user1 +0x80..+0x8c (ambient-probe.md 1b) | `ab7699ee` 4x4x6 | every frame | C | done, slice 37 (the Sage stopgap removed) |
| M7d | — GPU cull (main view) | `cull_gpu_dispatch` (`[x21+0xc80]`) | | | `4b03b304` (s30) | every frame | C | missing |
| M7e | — fluid simulation (not sky, slice 33) | `pass_fluid_sim 802adf20` | the fluid object `[x21+0xb68]` (`pass_fluid_depth`'s x0): `+0x30 == 1` and `+8` bit 3 (cleared) | 512x512 RGBA16F / RG16F grids | s30: 7 dispatches `6f2a263d`, `0f3a461a`, `45ab4d73`, `a95d2355`, `14058c1a`, `9273a012`, `35de103a` (`755a777a`, `27426cb3`, `c0303679` are vfx compute at `pass_scene_pipeline+0xea0`, not this) | every frame | C | missing. Deep RE 3 (C): the whole sim (object, view textures, area records, cUBO word by word, the 7 dispatches' bindings) is in fluid.md. Deep RE 7 (C): the area values are Vfx3 VolumeRenderer channels (Kokiri `Env_2DVolume_KokiriForest_00`, Deku `Env_2DVolume_InsideDekuTree_00` in Effect/static; fluid.md 3a, checked word by word against both captures), the fluid constants come from `fluid_ctor`, all bindings are resolved, and the state depends on the last ~n = time/dt steps (fluid.md 5a: reset frame, then n steps) |
| M7f | — vfx compute (1), `f_8007dcb0` | `gsys_vfx_compute` | | | | | C-code | out |
| M8 | sun shadow, mode 0 | `pass_sun_shadow 80668fc0`, keys 1-4 | `[x21+0x168]+0x1e98` bit 0 clear and `+0x1eb8 == 0` | cascades | | | C-code | (see M17) |
| M9 | reflection path | `f_8360b600` (`pass_reflection`), keys 5, 7-0xc, 0x10-0x12, `f_8360a1b0`, `f_836c3670` | `[x21+0x30f8] != 0` (branch at B28) | reflection_color/depth/blur, GBuffer | | | C-code (off in both captures) | missing |
| M10 | compute 12x1, viewport, SET_RT `[view+0x520]`; stage 1 | `f_8067fe20` → `pass_compute_12x1 8067ffb0` | | | k3 `f78bce74` 18x1x1, `3237af3d` 20x1x1 (I; `82a3a0b9` is M18's, slice 31) | every frame | I | missing |
| M11 | compute 242 | `pass_compute_242 80664d00` | `[x21+0x3b38] == 2` | | | | C-code | missing |
| M12 | prepass skip test | `f_835b3870` | unless `[x21+0x2ef8]` bit 7 | | | | C-code | |
| M13 | **depth prepass** | `pass_opaque 806685b0`: systex 4, key 5 | not (`[x0+8]+0x580 == 1` and view bit 4) | depth | jobs, LESS dw1 (s28: 241 draws) | every frame | C | in |
| M14 | soft-edge depth + ZPrePass/Blend | `pass_soft_edge_depth 80666d20`, key 6 (`pass_opaque+0x140`) | `[x0+8]+0x620` | SoftEdgeDepth | key 6: kokiri 12 job draws, dekutree 24 (s30) | every frame | C | missing |
| M15 | occlusion grid dispatch | `job_occlusion_grid_dispatch` | unless `+0x1a8` bit 0 | | (see W3) | every frame | C | missing |
| M16 | stage 4 (no-op); sun shadow mode 1 | `pass_sun_shadow` | `1e98` bit 0 set or `1eb8 == 1` | | | | C-code | |
| M17 | barriers; WaitEvent d88 (async #242) | | `[x21+0x1b60]+0x5c0` and 54dc bit 6; `[x21+0x168]+0x6a0` | | | | C | |
| M18 | stage 8: sun occlusion clear (not exposure) | `pass_sun_occlusion_clear 80660190` (`[x21+0xb50]` = the sun occlusion object, `sun_occlusion_init 80ecdd80`) | the stage-8 hook runs (B59: `[x1+0x18] == 8`); one dispatch per item (`[obj+8]`) | writes Occlusion = (1000, 0, 0, 0) | `82a3a0b9` 1x1x1 (s30 bt `80660234`; IR: one `WriteStorage128`); AglShader `effect_sun_occlusion_cs` TYPE 1 (the entry's +0x20; TYPE 0 at +0x10 is M37c's) | every frame | C | in (slice 32: one item, a 16-byte storage; nothing in the zoo reads it) |
| M19 | **linear depth grid** (NLD, half, quarter) | `pass_linear_depth_grid 8067d7a0` | the prepass ran | R32F 1920, 960, 480 | `cd9a8335` rt8, `f2ba477f` rt9, `a336b54d` rt10; grid `8df993dd`, `3018813b`, `fd958faa` (s30 chain: `pass_linear_depth` < `f_8067a5f0` < `f_8067c9a0` < `pass_linear_depth_grid`; half / quarter `pass_half_nld_max` < `f_80038030` < `f_8067a850`; grid `pass_occlusion_grid_gather` when `[[x0+8]+0x10e8] == 1` (0x8067d82c), read by the CPU cull `f_80365f00` only) | every frame | C | in (slice 30: the game's agl_common programs, full, half, quarter; the grid gather missing: CPU occlusion only) |
| M20 | stage 9: compute list #243 | `pass_screen_space_shadow 80664830`, `f_8065e9a0`, `pass_ssao`, `pass_ssao_work`, `pass_ssao_chain 802a0590` (`[x21+0xc28]`); signal ea8 | runs when `[[x21+0x1b60]+0x580] == 1` and `[x24+0x4dc]` bit 4 (0x806612a8-0x806612c4); the SSAO chain when `[ssao+0x1e8] == 1` (0x802a0590) | SSAO | s30: only `pass_ssao_chain` records: `171c34b2`, `de8569e5`, `bf75a630`, `de8569e5`, `bf75a630`; the other four record nothing in either scene | every frame | C | in (slice 30: the game's five programs, read by the mask) |
| M21 | stage 9: water-volume pass (water.md 4) | `pass_closest_surface 80299510` (`pass_scene_pipeline+0x13c0`, object scene `+0xc60`), helper `f_8029fef0`; wait cf8 | the frame's pass-bit union `& 0xc0000` (water_volume / _surface shapes, 0x802996c4) | 480x270 rt15-18 (water.md 4a: R32F, R16F, R32F, RG16F, RGBA32F + depth); output id5193 RGBA32F (`gsys_gbuffer_albedo`, B341 0x80663064) | AglShader `water_volume` DRAW_TYPE 0-3 over the o_water_volume(_surface) shapes (HF 1570-1624); kokiri: cube draws from a storage buffer, `3953931c`, `d7203064`, `ca79a158`, `ae130d43`, `405c39c8`, `ce21e1ec`, `b4bd5e51`, `3c40ed9a`; none in dekutree | | C (kokiri, HF) | built for model volumes (slice 48: the four sub-passes before the colour pass; the merge bound as `gsys_gbuffer_albedo` and the fog's water slot when it ran; no view test; Kokiri's primitive cubes not built) |
| M22 | **sun shadow cascades, mode 2** | `pass_sun_shadow`, keys 1-4 | `1e98` bit 0 clear and `1eb8 == 2` (Kokiri) | 3 x 1600² depth | kokiri k2 1600x1600 x144; none in s28 (indoors) | every frame | C | in |
| M23 | volume mask | `f_83618e70` (`pass_volume_mask`: "volume mask", "%d : depth/mask/raw") | unless the `[x21+0x2ed8]` entry +1 bit 0 | | | off in both s30 captures | C-code | missing |
| M24 | stage 0xa (no-op); `f_83620810`; `f_802731c0(0x2000)` | | | | | | C-code | |
| M25 | AO bilateral | `f_80947090` (`pass_ao_bilateral`: "ao_buffer", "bilateral(tmp)") | the M23 entry flag set | | | off in both s30 captures | C-code | missing |
| M26 | `f_80656e30`; `f_836189c0` | | `[x21+0x168]+0x640` | | | | U | missing |
| M27 | **stage 0xc: lighting block** | `pass_scene_pipeline` B154 | | | | every frame | C | |
| M27a | — froxel fog (#244); then the previous set is published as view slots 11/2/27/28 (0x80661ab0..0x80661b10, fog.md 7a) | `f_802b22a0` | | froxel volume | `ee7764a6`, `735456b1`, `27ee9883`, `1e2fcee3` | every frame | C | in (879/881/882/889) |
| M27b | — exposure sums, light visibility (#245) | `exposure_pass_sum_c` (`80661e74`), `_b` (`80661ef4`), `_a` (`80662098`), `light_visibility_pass 80658660` (`80662124`) | | buffers C, B, A (0x1010 bytes: a 16-byte header of atomic sums, 256 16-byte records), the lights' counters | `aba5e6af`, `435a0138`, `59207944`, `6214a97b`, each 1x1x1 of 16x16 (s30 call chains; blocks-sky-exposure.md "The exposure measurement") | every frame | C | missing (the zoo sets EV' = EV and the record's tint to 2^-EV; the inputs that block the passes are listed there) |
| M27c | — shadow prepass light buffer | `f_8065dca0` (`pass_shadow_prepass_light`) | `[x21+0xe37]` bit 3 | shadow_prepass_light_buffer(_temp, _half) | | every frame | C | missing |
| M27d | — local light shadows: static, updatable, dynamic | `f_80663ac0` → `pass_local_shadow_static`, `pass_local_shadow_updatable 80663f00`, `pass_local_shadow 80255be0` | `[ba8]+0xc0d` bit 7 for the last | 256² depth atlas + 1920 mask box | s28 rt12-19 256x256 model draws / `a3823aaf` x4; none in kokiri (no local lights) | every frame | C | missing |
| M27e | — depth reprojection | `pass_depth_buffer 8065c660` | | | | | C-code | missing |
| M27e2 | — **the sky draw** (`sky_postfx_sky`) | `sky_draw 802a5e20` (`pass_scene_pipeline+0x25b8`, after `draw_viewport`; sky.md "The chain" row 6) | `[[x21+0xc98]+0xbc0]` bits 2 and 5; in `sky_draw` bc0 & 0x1ffff & 0xffff0007 == 7 and the set's bytes +0, +1 == 1 | the set's LUT (W5), the skybin parts, the atmosphere block, a 0xec-byte view block → the HDR colour (s32 #3571; depth bound, test / write off), under the opaque colour (M31) | `92d275bc` (bt `802a653c` < `806628dc`; s30 "rt27", the old unmapped rt22) | every frame | C | in (slice 35: variation 16, the view block word by word, bit-exact against Kokiri's; the Sage Room's capture has no sky draw and its gate is not found, so the zoo draws one there too) |
| M27f | — wet mask | `pass_wet_mask` | `[x21+0xb80]+0x18 == 1` and `+0x38` bit 0 clear | | | | C-code | missing |
| M27g | — sun shadow mask (shadow_pre_pass_merge) | `pass_deferred_lighting` (+0x7a4 draw, s30 call chain) | | 1920 RGBA8 | rt23 `dba8de00`, FS `ce62c81d` | every frame | C | in (variation 51 / 48) |
| M27h | — deferred lighting | `pass_deferred_lighting 8066bec0` (`[x21+0xc30]`) | `[x27+0xd08]+0x248` and `0x80662a90-0x80662b00` | lit buffers | rt28 `1a291c2d`, `baa8a431` (13 tex), rt29 `f049ae0c` (14 tex) (I) | every frame | I | missing (the zoo lights in the forward colour pass) |
| M27i | — fog prepass depth, skin shading, fog half depth (`pass_scene_pipeline` 0x80662cec, 0x80662d50, 0x80662da0) | `pass_fog_prepass_depth 8028a7f0`, `pass_skin_shading 8028ca00`, `pass_fog_half_depth 80289590` | the fog object `[x21+0xb80]` (`fog_object_ctor 80dd9800`, `fog_object_init 80dd9ae0`): `+0x18 == 1`, `+0x38` bit 0 clear, view +6 bit 0 (prepass depth); skin shading: `[x21+0xc20]` | " Depth For FogPrePass " (1920 D32F, fog view +0x20, cleared 1.0) with the key draws FogPrePass::OpaWaterDepth / XluWaterDepth (`[x20+0x600]`, `+0x100`): the composite's cWaterDepth; skin shading's own targets (1920 rt32/33, 480x270 blurs, not read by the fog); the same water draws at 960 into the half depth, copied to #3612 (the copy at 0x80289cc0) | s32 kokiri: water depth 4 x `82d6442d` (Model program 1541) + 1 x `6393d9f1` into #3607; skin `1a291c2d`, `baa8a431`, `493d45d6`, `f049ae0c`, `e2289778`, blurs `8a5ced89`, `6bb1b84c`, `fd111287`; dekutree no water draws. (The old capture column, rt37 `0e5d6287` / rt39 `128f711b`, is M27j's fluid depth and fluid fog) | every frame | C | partial (slice 32: the water depth target and its clear, bound as cWaterDepth; the water key draws (their program for the key U), skin shading and the half depth's draws missing) |
| M27j | — shading-rate image, reduce prepass, fog water (0x80662ec8, 0x80662ee0) | `pass_reduce_prepass 8027a310`, `pass_fog_water 8028b110`, `pass_shading_rate_image` (`[x21+0xc10]`) | reduce prepass: the fog gates, `[[g_84ca2bc8]+0x13ee]` bit 6 and `vfx_group_has_emitters 8027be40` (group mask 0x400000); fog water: the fog gates; its fluid depth (`pass_fluid_depth 802ad020`) when fog +0x19 == 1 and the fluid object `[[[g_84c9e740]+0x1e8]+0xb68]` is set; its fluid fog (`pass_fluid_fog 80295650`) when `[sp+0x14]` bit 0 is clear and fog view +0x18 is set | 120x68 R8UI (VRS); "ReducePrePass" 960x540 RGBA16F (fog view +0x10) cleared (0, 0, 0, 1), vfx draws; "FogPrePass BeforeWataer" (c0, fog view +0) and "AfterWater" (c1, fog view +8), 960x540 RGBA16F, cleared to fog +0x28 = (0, 0, 0, 1), then vfx (method 5), fluid fog, vfx (3): the composite's cFogPrePassBeforeWater / cFogPrePass and M37c's cReducedBuffer | rt41 `b565bc4f`; s32 kokiri: ReducePrePass clear into #3613 (s30 #3612); pair #3616 / #3615 cleared (0,0,0,1); fluid depth `0e5d6287` (960 #3688), fluid fog `128f711b` (both scenes) | every frame | C | partial (slice 32: the BeforeWater / AfterWater pair and its clear; fluid depth / fluid fog missing (no fluid object); ReducePrePass not recorded (no vfx); VRS optional). Deep RE 2 (C): the vfx are the scene banc's `EftLoc_*` emitters selected by their DrawPass (5, then 3; 22 for ReducePrePass), and the fluid fog is the Deku / Kokiri ground fog; both in sample_dekutree / kokiri_day / hyrulefield_child, see fog.md 4-6; Deep RE 3: the fluid depth / fluid fog inputs (area records, cUBO, the density grid) in fluid.md. Deep RE 9: all 164 HF method-5 draws identified (vfx-sim.md 1; the Zora River waterfall eset of a model's ELink user is 107 of them), the DP 22 Env_Fog particle sets and the fluid determinism patch points (vfx-sim.md, fluid.md 5b) |
| M27k | — env UBOs, `f_802b9490` (`[x21+0xe48]`) | `ubo_env_block_write` x5 | | | | every frame | C-code | partial (the zoo writes the env block from the palette) |
| M28 | stage 0xd, DeferredShading | `f_8360daf0` → key 0xe, `f_8360dbe0` | `f_8360daf0` returns true | | | | C-code (U whether on) | missing |
| M29 | `f_8028c510`; stage 0xf | | | | | | U | |
| M30 | depth silhouette | key 0x13, 0x14 (`pass_opaque_xlu+0xa44`) (via `f_8360dcd0`: 0x21, 0x22) | | | key 0x14: kokiri 12, dekutree 24 job draws; key 0x13 never called (s30) | every frame | C (0x14); C-code (0x13) | missing |
| M31 | **opaque colour** | systex 0xf, key 0x15 | always | HDR colour | jobs, EQUAL (s28: 218 draws) | every frame | C | in (foliage first; lighting forward) |
| M32 | `f_8067acb0` | | `[x21+0x1b60]+0x620` | | | | U | |
| M33 | NLD rebuild when no prepass | `f_8360d9b0` → `f_8067c9a0` ("NLD", "Depth(Half)", "Adjust", "Water") | the prepass did not run | | | | C-code | n/a |
| M34 | XluDepthFill, XluSeal | key 0x16 (`pass_opaque_xlu+0xac0`, right after 0x13 / 0x14, before M33); systex 0x12, key 0x17 (`+0xb5c`, after M33) | | | 0x16: 1 draw both; 0x17: kokiri 10, dekutree 1 (s30) | every frame | C | missing |
| M35 | visualize / pick | `f_83614030`, `f_83614120` | `[x21+0x32f0]` | | | | C-code | out (debug) |
| M36 | compute list end + submit | `f_80272ae0`, `f_802731c0` | | | | | C | |
| M37 | **stage 0x10** | `pass_scene_pipeline` B4 | | | | every frame | C | |
| M37a | — shading-rate palette | `[x21+0xc10]` | | | | | C-code | missing (VRS) |
| M37b | — stars | `pass_stars 80663980` (`[x21+0xc38]`: StarCtx, StarFieldCtx) | `[stars+0x700] == 1` | | `11663c87` (post-chain 1); no draw in either s30 capture (bt `80663...` absent, day / indoor) | night | C-code (off in all captures) | missing (nothing to draw in the four samples) |
| M37c | — sun occlusion | barrier, `pass_scene_dispatch 8065fa70` (`[x21+0xb50]`, program "effect_sun_occlusion_cs": cReducedBuffer, cParameters, Occlusion; `sun_occlusion_program_bindings 80b693b0`) | `[x21+0xb50] != 0` | atomic min of 1000 x cReducedBuffer.a over 8x8 texels at the sun's screen point (cParameters.xy) into Occlusion | `600f56f6` 1x1x1 (s30 bt `8065fc80` < `80660604`), TYPE 0; cReducedBuffer (`f_802a67c0` slot 0) = fog view +0x28, the BeforeWater target of M27j (s30 #3615 = s32 #3616), when `[obj+0x20]` is the fog object with its gates; else view +0x4958 (`[obj+0x20]` null) or the default `[[g_84ea1ba8]+0x18]`; cParameters = the item's +0x90 ubo object (s30: (1.26, 2.62, 1.0, 1.0)), its writer U (only `scene_env_wm_apply` 0x803dbfc0, `[obj+0x34]` = a param's +0xfc, found); no GPU reader of Occlusion in the frame (CPU, reader U) | every frame | C | missing (slice 32: its input BeforeWater is in; not run while cParameters' writer is untraced; its output only reaches the CPU) |
| M37d | — volume fog composite TYPE 2 | `f_802a7380` (`[x21+0xb80]`, the fog object) | | | rt45 `1c3387c4` (I) | every frame | I | in |
| M37e | — `f_802ab030` (`[x21+0xbd8]`) | | | | rt46 occlusion queries `950563ab` 480x270 (I) | | U | missing |
| M37f | — Indirect Opa/Xlu after Opa | systex 0x1d, `pass_key_draw` x2 ("Model(IndirectOpaAfterOpa)") | `[view+0x600]` | | | | C-code | missing |
| M38 | vfx compute (tail) | `gsys_vfx_compute` (x4=1) | | | | every frame | C-code | out |
| **L** | **step kind 5: `layer_scene_layers`** | | `[view+0x54dc]` bit 0 | | | | | |
| L1 | half colour | `pass_half_color` (`+6` bit 0, view `+0xa` bit 1) | | 960 colour | rt51 `ba5be890` | every frame | C | partial (a half copy before the first translucent: GUESS placement) |
| L2 | hook 0 (FullDepthCopy), water | `pass_scene_layers_b 80668370`: keys 0x18 OpaWater, 0x19 XluWater; hook 1 | `+6` bit 0 | | key 0x19 (`pass_scene_layers_b+0x84`): kokiri 5, none in dekutree (s30) | every frame | C | partial (water drawn with the opaque, after the half copy) |
| L3 | **translucent** | systex 0x14, 0x18, key 0x1a Xlu | `[view+0x4d48]` bit 0 | | | every frame | C | partial (back to front: GUESS) |
| L4 | hook 2; second half colour | `pass_half_color` | `+5` bit 7 | | | | C-code | missing |
| L5 | indirect: OpaIndirect, XluIndirect, XluIndirectPtcl | systex 0x15, keys 0x1b, 0x1c, 0x1d | any of `[view+0x4e18/0x4ee8/0x4fb8]` bit 0 | | key 0x1d (`layer_scene_layers+0x338`): kokiri 5, dekutree 6 (s30) | every frame | C (0x1d) | missing |
| L6 | ReducedBuffer/Xlu | `f_8027f2b0`: systex 0x16, key 0x1e; `f_8360def0`: systex 0x17, key 0x1f | | 480x270 | | | C-code | missing |
| L7 | shadow mask temp | `f_83626e70` (`pass_shadow_mask_temp_draw`) | `[x20+0xd00]`, `[+0xae8]+0x840 == 1`, `+0x5d0` bit 0 | | | | C-code | missing |
| **P** | **step kind 7: `layer_post_effects`** | | `54dc` bit 0 | | | | | |
| P1 | hook 0; `f_8027f4c0`; hook 2 | | | | | | U | |
| P2 | radial blur | `f_8361b770`, `f_8361aee0` / `f_8361b1a0` ("radial_blur_HalfBuffer"), `f_8361b890` (`[x22+0x1af8]`) | `[x22+0x1aa0]+0x860 == 1` | | | | C-code | missing |
| P3 | vfx draw method 7 | `f_8027c330(…, 7)` | `[x24+0x13ec]` bit 7 and the draw-method mask 0x80 | | rt58 particles (I) | every frame | C | out |
| P4 | hook 1; depth analysis, DOF | `f_8067e030` < `pass_vrs_bilateral` (`0ba2f076`, `53fcaee4`); `pass_dof` < `pass_dof_stage` (s30 call chains) | | | `0ba2f076`, `53fcaee4`; `0f72307d`, rt56 `fde3faeb` | every frame | C | in (DOF mip, final) |
| P5 | fog TYPE 3 | `f_802a54e0` < `pass_vrs_bilateral+0x404` (s30) | | full-screen draw into the HDR colour, blend on; reads the full NLD (#3672), the half NLD (#3578) and the 960x540 RGBA16F #3612 = ReducePrePass's target (fog view +0x310; M27j), also read by the VRS 120x68 pass; gate: the fog gates and fog view +0x10 (ReducePrePass's target) set, which `pass_vrs_bilateral` frees each frame (0x802747e0-0x8027481c) | rt57 `1371acdc` (VS `a91f8e8c`, FS `0996f709`) | when ReducePrePass ran (vfx in group 0x400000) | C | not recorded in the samples' zoo frames (no vfx: ReducePrePass is not recorded, so neither is TYPE 3) |
| P6 | vfx draw method 9, `f_8025d950` | `f_8027c330(…, 9)` | `[x25+0x13ed]` bit 1 | | | | C | out |
| P7 | visualize | `f_8027e440` | `[x22+0x32f0]` | | | | C-code | out (debug) |
| P8 | `f_8027f950`, `f_80273120` | | | | | | U | |
| P9 | motion blur | `f_83579320`, `f_8357aa80` (`pass_motion_blur`) | `[x22+0x19f0]+0x920 == 1` | aglMotionBlur::tmp_tex | | | C-code | missing |
| P10 | **bloom** | `pass_bloom_stage 8027e6c0`, `f_8027f3a0` | `[sp+0xc]` bit 5 | | `3d60e929`, `0ec6887a`, `90fcf91a`, `3fd7fda7`, `327d63b5`; rt60-75 | every frame | C | in |
| P11 | hook 3; depth grid compute | `f_8067e030` (s30: called from `pass_vrs_bilateral`, see P4) | | | | | C-code | missing |
| P12 | XLU z-prepass | systex 0x1b, `f_80680b80` (`pass_xlu_zprepass`) | `+0x504 == 1` | | | | C-code | missing |
| P13 | **tonemap** | U (in the post step, after bloom) | | | rt77 `e3e07e0e` | every frame | I | in |
| P14 | `f_835a5a20`, `f_8360c0a0`, `f_834c2000`, `f_8360de60` (half colour) | | `[x22+0x2f08]+0x5e0`, `+0x560` and 54d9 bit 6, `[x22+0x1aa0]+0x7a0` | | | | U | missing |
| **A** | **step kind 9: `layer_step_kind9`** | | | | | | | |
| A1 | **SMAA** | `f_80270b10` (`pass_aa`) → `pass_smaa 80270da0`, `pass_aa_color` | | color(AA) | `26fe0c70`, `685adb41`, `e7a39928` | every frame | C | in |
| A2 | AfterToneMapping | key 0x20 | | | | | C-code | missing |
| A3 | `f_8027aa60` ("copy"), `f_80270700` list end | | | | | every frame | U | |
| **F** | **frame tail** | | | | | | | |
| F1 | UI | `pass_draw_main_screen 802ab6c0` (MergeShader) | | | | every frame | C | out |
| F2 | present copy | `pass_final_blit 80285b00` | | 1920 sRGB | k4 `3a537638` | every frame | C | in |

### 1.1 CPU work feeding the GPU

| work | function | mark | zoo |
|---|---|---|---|
| model scene job: draw-list build, per-shape walk | `f_800998a0` → `f_8009bb80`, `f_812342c0` (hook +0x48) | C | partial (the zoo builds its own list) |
| occlusion grid read, CPU occlusion cull | `f_80365f00` → `f_80822260` / `f_808226e0` | C | missing (draws everything) |
| render job record (depth state per pass) | `render_job_record 80084de0` | C | in (slice 28) |
| foliage lists | hook +0x50 `f_802910a0` | C | partial (Moss, Turf, Undergrowth4 chain with leaf / leaf_near / stalk / flower draws (slice 42: each drawer's record per pass and cascade, foliage.md 8); Stone (slice 43); LowTree / Ornament impostors and leaves (slice 45); Hyrule Field: forest `foliage_forest_draw 82c01af0` (prepass and colour only, never zonly or cascades) and blade `foliage_blade_draw 801a3d00` (cascades 0 / 1, not 2), foliage.md 8; UboCtx writer mapped member by member (foliage.md 6); captured UboCtx / ShootLeaf / ShootBranch / moss / node pool / leaf and flower blocks) |
| light lists, light visibility | cluster lists: agl_common `view_frustum_cluster` var 0 + 2 by `view_frustum_cluster_dispatch 80295f30` (output = gsys_view_proj_data); the main view's c3 0x940 header is the default 1x1x1 in every sample, so the FS reads cluster 0 only (lights.md 2); `light_visibility_pass 80658660` not read | C (cluster pass), U (CPU writers, header writer) | missing (slice 39: traced only, lights.md) |
| probe interpolation | not in `pass_env_cube_compute` (slice 36); the program `4b03b304` (`light_probe_interpolator`, light-probes.md) is dispatched by `cull_gpu_dispatch 80364080` (s30 bt `8036460c` < `pass_scene_pipeline` 0x8066104c, M7d) # ? the label calls that the query object's culling dispatch | C (recorder); purpose ? | partial (CPU bake) |
| exposure | `exposure_light_readback 80357060` (the sums' moving averages), `scene_env_value_adjusted 803d94b0` (EV'), `scene_env_wm_apply 0x803dab48` (+0x3a8 = palette colour 0x52); stage 8 is not exposure (M18) | C | partial (EV' = EV; tint 2^-EV) |
| dynamic resolution | `f_8007c120` (GPU timestamps `f_80354060`) | C | missing (fixed 1920x1080; not needed) |
| Vfx3 calc job | `f_8007f340` → `f_81270540` | C | out |

## 2. Captures against the code

**Mapped** (C or I): every group of the s28 3D list in section 1's order, the worker list (W2-W7), the job draws
(keys 5 and 0x15), the cascades and cube faces of kokiri, and the k4 present.

**Unmapped capture groups** (in the capture, no traced recorder):
- worker list: rt1/rt2 80x45 `02887b95`, `0777e778` x78 (dekutree); `138596a0`; `7984161d` 504x1x1.
- main list: rt24-26 960x540, rt31-33 480x270, rt55
  `65ecafe5`; the 64x64 / 64x16 compute set in #239 (assigned to M7d by order only).
- (settled in 2.1: the 480x270 depth draws are M3's depth probes; the DOF, depth analysis and fog TYPE 3 recorders
  are P4 / P5.) The tonemap's recorder (P13) is still U.

**Code entries not in the captures** (condition off): the reflection path (`[x21+0x30f8] == 0`), the snapshot (54dc
bit 2), soft-edge depth (`[+8]+0x620`), sun-shadow modes 0 and 1 (Kokiri runs mode 2), the cascades in s28 (indoors),
local shadows in kokiri (no local lights), motion blur (`+0x920`), radial blur (`+0x860`), the wet mask, the
visualize / pick debug passes (`[x21+0x32f0] == 0`), DeferredShading (key 0xe, `f_8360daf0`), the indirect layers
(the `+0x4e18/0x4ee8/0x4fb8` bits), and the reflection keys 7-0xa, 0x10-0x12. Which of the conditional passes run in
a given scene is settled by the pass-key drawlog below.

### 2.1 The pass-key captures (slice 30)

`debug.drawlog` now logs, on every job draw and dispatch, ` key <x3>` (`render_job_record`'s x3: the pass-key pointer
= the pipeline + 0x3830 + index · 0xd0) and ` bt <x30> <return addresses up the x29 chain>` (the guest call chain,
`MkwVkHost::guest_frames`, `runtime/nvn_native.c nvn_guest_frames`), and on each job call a `direct: drawlog job call
key .. draws .. rt ..` line (`renderer/vk_pass.cpp pass_call`). The index comes from the `pass_job_caller` call site's
`mov w2, #imm`. Runs `work/oot/runs/s30_kokiri_keys`, `s30_dekutree_keys` (present 1500); one pipeline owner in both.

| key | call site | kokiri draws | dekutree draws |
|---|---|---|---|
| 5 ZPrePass | `pass_opaque+0x60` | 535 | 219 |
| 6 ZPrePass/Blend | `pass_opaque+0x140` | 12 | 24 |
| 1-3 cascades | `pass_sun_shadow_cascade_caller+0xa8` < `pass_sun_shadow+0x160` | 1600² x3 | none |
| 0x15 Opa | `pass_opaque_xlu+0x948` | 531 | 201 |
| 0x14 AfterDepthSilhouette | `pass_opaque_xlu+0xa44` | 12 | 24 |
| 0x16 XluDepthFill | `pass_opaque_xlu+0xac0` | 1 | 1 |
| 0x17 XluSeal | `pass_opaque_xlu+0xb5c` | 10 | 1 |
| 0x19 XluWater | `pass_scene_layers_b+0x84` | 5 | none |
| 0x1a Xlu | `layer_scene_layers+0x1bc` | 48 | called, 0 draws |
| 0x1d XluIndirectPtcl | `layer_scene_layers+0x338` | 5 | 6 |

Key 0x13 is never called. Main 3D list order seen (both scenes; recorders from the call chains): depth probes (M3),
`f_8027b1b0` 512² (M6), vfx compute, `pass_mip_chain_compute` (M7b), `pass_env_cube_compute` (M7c),
`cull_gpu_dispatch` (M7d), `pass_fluid_sim` (M7e), vfx compute, `pass_compute_12x1`, `job_occlusion_grid_dispatch`, keys
5 and 6, `f_80660190` (stage 8), the NLD chain and grid gather (M19), `pass_ssao_chain` (M20), `pass_closest_surface`
(M21, kokiri), the cascades, froxel fog, exposure sums, light visibility, `pass_local_shadow` (kokiri 1024² x18 and a
1920 draw; dekutree 4 x 256²), `sky_draw` (M27e2; slice 33), `pass_wet_mask`, `pass_deferred_lighting` (the mask merge at +0x7a4),
fog prepass depth, skin shading, fog half depth, fog water, `f_802a81e0` (VRS 120x68), keys 0x15, 0x14, 0x16, 0x17,
`pass_scene_dispatch`, the fog composite `f_802a7380`, the 480x270 occlusion draws (`f_802ab030`, `f_80684b20`), then
step 5 (`pass_half_color`, 0x19, 0x1a, `pass_half_color`, 0x1d), step 7, step 9 (`pass_copy_aa` < `pass_smaa` <
`pass_aa`, `smaa_ndsr_blend_dispatch`).

## 3. Missing, in frame order

| # | pass | depends on | size |
|---|---|---|---|
| W3 / M15 | occlusion depth, grid, queries | prepass depth | M |
| W5 | sky in-scatter LUT bake, `sky_analyze` on the GPU (replace the captured LUT) | the bake pass itself (loaders done, slice 34) | M |
| M27e2 | the sky draw into the HDR colour | W5, the view block (`sky_draw`, formulas not read) | M |
| W6, W7 | env cube capture, raw mips (`cubemap_mipmap`), copy (`texture_cube_map`) (traced, slice 36: ambient-probe.md 2.0) | the cube sky `[ca0]` bake + draw, the cube-map lists, terrain cube programs, bake lights (list U) | M |
| M7b | interaction / water wave sim | | M |
| M7c | env cube analyze on the GPU (`ab7699ee`, the probe cube at LOD 1) | W6, W7 | S |
| M7e | fluid simulation | the fluid object (all 7 dispatches in sample_dekutree and kokiri_day; feeds the fluid fog, fog.md 5); ready to implement: fluid.md 3a / 4 / 4a / 5 / 5a | M |
| M14 | soft-edge depth, ZPrePass/Blend | prepass | S |
| M37c | sun occlusion dispatch (M18 is in) | cParameters' writer (U); its reader is on the CPU (U) | S |
| M21 | closest surface | M19 | S |
| M23, M25 | volume mask, AO bilateral | M20 | S |
| M27b | light visibility, exposure sums, and the CPU averages / EV' (blocks-sky-exposure.md) | the exposure param struct (U), the cascades, the probes, light lists | M |
| M27c | shadow prepass light buffer | M19 | S |
| M27d | local light shadows (static, updatable, dynamic) | light lists, M27c | L |
| M27e, M27f | depth reprojection, wet mask | | S |
| M27h | deferred lighting | M20, M27d, M27g | L |
| M27i | water depth key draws (FogPrePass::OpaWaterDepth / XluWaterDepth: their program for the key U), skin shading, the half depth's draws | M19 | M |
| M27j | fluid depth and fluid fog (the fluid object), ReducePrePass (vfx) | M27i | M |
| M30, M34 | depth silhouette, XluDepthFill, XluSeal | M31 | S |
| M37b | stars | | S |
| M37e, M37f | `f_802ab030`, indirect after opa | | S |
| L1-L3 | half colour placement, water, translucent order (traced: kind 5 after kind 4, keys 0x18, 0x19, 0x1a) | M31 | S |
| L5, L6 | indirect layers, reduced buffer | L3 | M |
| P5 | fog TYPE 3 | M27j's ReducePrePass (vfx) | S |
| P11, P12, P14 | depth grid, XLU z-prepass, the tail calls | | S |
| A2 | AfterToneMapping | A1 | S |
| M27j, M37a | shading-rate image (VRS) | | S (optional) |
| M9 | reflection path | | L (off in both scenes) |

## 4. Untraced

- The layer step order and which agl::lyr layer is which (data at init; engine-layers.md 6.2 gives the probe).
- The tonemap's recorder inside `layer_post_effects` (P13). The 512² draw M6 matched by order (`f_8027b1b0`, vfx).
- The sky (slice 33, sky.md): the agl parameter file that sets `static_rayleigh_scattering_coeff`,
  `static_mie_scattering_coeff` and `ground_color`; the palette names of values 0x3b-0x3e and 0x6b-0x71 (by value only);
  `sky_draw`'s view-block formulas; `pass_sky_a` / `pass_sky_b` (M6), whose purpose is open.
- The writer of the SSAO Detect block (`ssao_compute_detect` u0, the object `[x21+0xc28]` itself, bound by
  `pass_ssao_chain`): its values are `gsys/ModelSceneShadowParam` `SSAO` fields (shadows.md 4a), the packing function U.
- The condition of the closest-surface pass (M21: kokiri only).
- `f_80278650`, `f_80656e30`, `f_836189c0`, `f_8028c510`, `f_8067acb0`, `f_8027f950`, `f_80273120`, `f_8027aa60`;
  keys 7-0xa, 0xf, 0x21, 0x22.
- The exposure param struct `[[exposure+0x390]+0x150]` (the sum passes' sample window and depth range, the average lengths +0x98 / +0x7c / +0x5c), the writer of exposure +0x310, the palette names of colour 0x52 and of `f_803e57d0` index 0x23; the CPU reader of the sun occlusion word (slice 31); the writer of the sun occlusion item's cParameters (+0x90 ubo object), slice 32.
- The program the water materials take for the FogPrePass::OpaWaterDepth / XluWaterDepth keys (`[fog view+0x600]`; s32: Model program 1541, `82d6442d`, and `6393d9f1`), and `pass_skin_shading`'s inputs (slice 32).
- The writer of AglDepthBufferExView +0x300 (32, 18).
- The worker list's 80x45 pair's condition; rt24-26, rt31-33, rt55 of the main list (rt22 / rt27 is the sky draw,
  M27e2). (`138596a0` / `7984161d`:
  `f_80295f30` < `pass_compute_242` < `layer_decals_static_shadow`, s30.)
